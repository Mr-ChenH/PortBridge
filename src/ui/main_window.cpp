#include "ui/main_window.hpp"
#include <QCloseEvent>
#include "ui/protocol_debug_page.hpp"
#include "ui/port_bridge_page.hpp"
#include "ui/http_project_store.hpp"
#include "ui/workflow_page.hpp"
#include "ui/record_model.hpp"
#include "ui/byte_text_preview.hpp"
#include "ui/background_job.hpp"
#include "ui/background_worker.hpp"
#include "ui/connection_dialog.hpp"
#include "ui/design_widgets.hpp"
#include "ui/workspace_project_dialogs.hpp"
#include "ui/device_debug_dialogs.hpp"
#include "ui/theme_stylesheet.hpp"
#include "ui/byte_inspector_panel.hpp"
#include "ui/waveform_plot_widget.hpp"
#include "ui/protocol_parser_panel.hpp"
#include "ui/ansi_sgr_parser.hpp"
#include "ui/serial_hotplug_filter.hpp"
#include "ui/modbus_workbench_page.hpp"
#include "ui/mqtt_workbench_page.hpp"
#include "portbridge/analysis_pipeline.hpp"
#include "portbridge/file_transfer_engine.hpp"
#include "portbridge/local_mcp_bridge.hpp"
#include <QKeyEvent>
#include <QStyleFactory>
#include <QFrame>
#include "portbridge/session_controller.hpp"
#include "portbridge/workspace_project.hpp"
#include <QApplication>
#include <QInputDialog>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QPersistentModelIndex>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QHostAddress>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QNetworkInterface>
#include <QPainter>
#include <QPainterPath>
#include <type_traits>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProgressBar>
#include <atomic>
#include <thread>
#include <QSaveFile>
#include <QScrollBar>
#include <QScrollArea>
#include <QSerialPortInfo>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStorageInfo>
#include <QTableView>
#include <QTabWidget>
#include <QTabBar>
#include <QPlainTextDocumentLayout>
#include <QTextDocumentFragment>
#include <QTextBlock>
#include <QTextBlockUserData>
#include <QJsonParseError>
#include <QTextCursor>
#include <QTimer>
#include <QToolButton>
#include <QWidgetAction>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFontDatabase>
#include <algorithm>
#include <cmath>
#include <deque>

namespace portbridge {
namespace {
QString fromStd(const std::string& s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
std::string toStd(const QString& s) { const auto b = s.toUtf8(); return std::string(b.constData(), std::size_t(b.size())); }
QString bytesLabel(double n) {
    if (n >= 1024.0 * 1024 * 1024) return QStringLiteral("%1 GiB").arg(n / (1024.0 * 1024 * 1024), 0, 'f', 2);
    if (n >= 1024.0 * 1024) return QStringLiteral("%1 MiB").arg(n / (1024.0 * 1024), 0, 'f', 2);
    if (n >= 1024) return QStringLiteral("%1 KiB").arg(n / 1024, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(n, 0, 'f', 0);
}
QString transportText(TransportKind k) {
    switch (k) { case TransportKind::Serial: return QStringLiteral("串口"); case TransportKind::TcpClient: return QStringLiteral("TCP 客户端"); case TransportKind::TcpServer: return QStringLiteral("TCP 服务端"); case TransportKind::Udp: return QStringLiteral("UDP"); } return {};
}
template<class T> T* named(T* w, const char* name) { w->setObjectName(QString::fromLatin1(name)); return w; }
QPushButton* button(const QString& text, const char* name) { auto* b = named(new QPushButton(text), name); b->setAccessibleName(text); b->setCursor(Qt::PointingHandCursor); return b; }
QLabel* label(const QString& text, const char* name = nullptr) { auto* l = new QLabel(text); l->setTextFormat(Qt::PlainText); if (name) named(l,name); return l; }
QComboBox* combo(const QStringList& items, const char* name) { auto* c = named(new QComboBox, name); c->setMinimumContentsLength(1); c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); c->addItems(items); return c; }
QString eolText(const QString& value) { return value == QStringLiteral("none") ? QStringLiteral("无") : value; }
QComboBox* eolCombo(const char* name) { auto* c = combo({QStringLiteral("无"),"CR","LF","CRLF"},name); for(int i=0;i<c->count();++i)c->setItemData(i,i?c->itemText(i):QStringLiteral("none")); return c; }
void selectEol(QComboBox* c,const QString& value) { c->setCurrentIndex(std::max(0,c->findData(value))); }
QComboBox* makeChecksumCombo(const char* name) {
    auto* c = combo({QStringLiteral("无"), QStringLiteral("Modbus CRC16"), QStringLiteral("CRC16-CCITT"), QStringLiteral("CRC32"), QStringLiteral("XOR 异或"), QStringLiteral("Sum8 累加和")}, name);
    const QStringList ids{QStringLiteral("none"), QStringLiteral("ModbusCRC16"), QStringLiteral("CRC16CCITT"), QStringLiteral("CRC32"), QStringLiteral("XOR"), QStringLiteral("Sum8")};
    for (int i = 0; i < ids.size(); ++i) c->setItemData(i, ids[i]);
    return c;
}
void selectData(QComboBox* c, const QString& value) { c->setCurrentIndex(std::max(0, c->findData(value))); }
QString checksumLabel(const QString& value) {
    if (value == QStringLiteral("ModbusCRC16")) return QStringLiteral("CRC16-MB");
    if (value == QStringLiteral("CRC16CCITT")) return QStringLiteral("CRC16-CCITT");
    if (value == QStringLiteral("CRC32")) return QStringLiteral("CRC32");
    if (value == QStringLiteral("XOR")) return QStringLiteral("XOR");
    if (value == QStringLiteral("Sum8")) return QStringLiteral("SUM8");
    return {};
}
class SerialPortItemDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        const auto desc = index.data(Qt::UserRole + 1).toString().trimmed();
        if (!desc.isEmpty() && !option->text.contains(QStringLiteral("·")))
            option->text = option->text + QStringLiteral("  ·  ") + desc;
    }
};
void chineseButtons(QDialogButtonBox* buttons,const QString& save) { buttons->button(QDialogButtonBox::Save)->setText(save); buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消")); }
QSpinBox* spin(int min, int max, int value, const char* name) { auto* s = named(new QSpinBox,name); s->setRange(min,max); s->setValue(value); return s; }
QWidget* panel(QLayout* l) { auto* w = new QWidget; w->setLayout(l); return w; }
QScrollArea* scrollPanel(QWidget* w) { auto* s = new QScrollArea; s->setWidgetResizable(true); s->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); s->setFrameShape(QFrame::NoFrame); s->setWidget(w); return s; }
QFont fixedFont() { return design::font(13, true); }
QHBoxLayout* rowLayout() { auto* l = new QHBoxLayout; l->setContentsMargins(0,0,0,0); l->setSpacing(7); return l; }
void buddy(QFormLayout* f, const QString& text, QWidget* field) { auto* l = label(text); l->setBuddy(field); field->setAccessibleName(text); f->addRow(l,field); }

class Trend final : public QWidget {
public:
    explicit Trend(QWidget* p = nullptr) : QWidget(p) { setObjectName("throughputTrend"); setAccessibleName(QStringLiteral("真实接收吞吐趋势，最近 60 秒")); setMinimumHeight(65); setMaximumHeight(75); clock.start(); }
    void sample(double v) { const auto now=clock.elapsed(); points.emplace_back(now,std::isfinite(v) ? std::max(0.0,v) : 0.0); while (points.size() > 240 || (!points.empty() && now-points.front().first>60000)) points.pop_front(); update(); }
    void clear() { points.clear(); clock.restart(); update(); }
    void theme(bool d) { dark = d; update(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing);
        const auto theme=design::soft::colors(dark);
        const QColor muted=theme.muted,line=theme.border,accent=theme.accent;
        p.setFont(design::font(11));p.setPen(muted);p.drawText(0,18,QStringLiteral("接收吞吐"));
        p.setFont(design::font(16,true,true));p.setPen(accent);p.drawText(0,43,QStringLiteral("%1 MB/s").arg(points.empty()?0:points.back().second/1e6,0,'f',3));
        p.setFont(design::font(9,true));p.setPen(muted);p.drawText(0,61,QStringLiteral("最近 60 秒 · 实测"));
        QRectF r(170,9,std::max(1,width()-180),height()-33);
        p.setPen(QPen(line,1,Qt::DashLine)); for (int n=0;n<3;++n) p.drawLine(QPointF(r.left(),r.top()+r.height()*n/2),QPointF(r.right(),r.top()+r.height()*n/2));
        double peak=1; for (const auto& entry:points) peak=std::max(peak,entry.second);
        p.setPen(muted); p.drawText(QPointF(r.left(),height()-7),QStringLiteral("−60 s")); p.drawText(QPointF(r.right()-38,height()-7),QStringLiteral("现在"));
        QPainterPath path; std::size_t n=0;
        const auto now=clock.elapsed();
        for (const auto& entry:points) { QPointF point(r.right()-r.width()*double(now-entry.first)/60000,r.bottom()-r.height()*entry.second/peak); if (!n) path.moveTo(point); else path.lineTo(point); ++n; }
        if(points.size()>1){auto area=path;area.lineTo(r.right(),r.bottom());area.lineTo(path.pointAtPercent(0).x(),r.bottom());area.closeSubpath();QColor fill=accent;fill.setAlpha(14);p.fillPath(area,fill);}p.setPen(QPen(accent,1.7));p.drawPath(path);
    }
private: std::deque<std::pair<qint64,double>> points; QElapsedTimer clock; bool dark=true;
};
}

struct MainWindow::Impl : QObject {
    MainWindow* q;
    SessionController* c;
    SessionController *parkedController=nullptr,*browseController=nullptr;
    int parkedProfile=-1;
    RecordModel* parkedModel=nullptr;
    QTextDocument* parkedDocument=nullptr;
    std::uint64_t parkedOrdinal=0,parkedOmitted=0;
    QString parkedError;
    int parkedTextFormat=0;
    Command parkedComposer;
    QString parkedRecordDirectory;
    int parkedRotation=0,parkedDuration=0,parkedRecordQueue=0;
    QComboBox* textFormat=nullptr;
    QSpinBox* bytePage=nullptr;
    std::uint64_t inspectedOrdinal=0;
    bool emptyInspectorRendered=false;
    QPersistentModelIndex inspectedIndex;
    int inspectedPage=0;
    bool inspectedDark=false;
    design::Assets assets;
    QPushButton* navigation[4]{};
    QPushButton* railNavigation[4]{};
    WorkflowPage* workflowPage=nullptr;
    QVector<ConnectionConfig> workflowOwnedConfigs;
    QByteArray communicationShellState;
    QPushButton *ordinaryMode=nullptr,*fastMode=nullptr;
    QWidget* noticeBar=nullptr;
    QPushButton *highSpeedRecordAction=nullptr,*exitHighSpeedAction=nullptr;
    QLabel *eyebrow=nullptr,*profileCount=nullptr,*interfaceInfo=nullptr,*healthTitle=nullptr,*healthDetail=nullptr,*transportTag=nullptr;
    QProgressBar* queueMeter=nullptr;
    QLabel* metricNotes[4]{};
    QLabel* metricTags[4]{};
    QLabel* byteTextStatus=nullptr;
    QLabel* diagnosticValues[7]{};
    QFormLayout *localForm=nullptr,*advancedForm=nullptr;
    QVBoxLayout* connectionLayout=nullptr;
    QGridLayout* remoteLayout=nullptr;
    QLabel *remoteAddressCaption=nullptr,*remotePortCaption=nullptr;
    QWidget* udpSendFields=nullptr;
    QHBoxLayout* udpTargetLayout=nullptr;
    QLabel* udpTargetStatus=nullptr;
    QLabel* localPortCaption=nullptr;
    QWidget *advancedFields=nullptr,*quickChips=nullptr;
    QHBoxLayout* quickChipLayout=nullptr;
    QSettings settings;
    QVector<ConnectionConfig> profiles;
    QVector<Command> commands;
    QVector<AutoReplyRule> autoReplyRules;
    QVector<ProtocolParserRule> parserRules;
    QSet<QString> corruptedAssets;
    QVector<Command> history;
    bool loading=false, dark=true, stateDirty=true;
    int profileIndex=0, ticks=0;
    std::uint64_t lastDisplaySequence=0,streamOmittedCharacters=0;
    QSplitter *shell=nullptr,*dataSplitter=nullptr,*workspaceSplitter=nullptr;
    QList<int> composerSplitSizes;
    QToolButton* expandComposer=nullptr;
    QWidget* trendPanel=nullptr;
    QStackedWidget *pages=nullptr,*transportForms=nullptr,*workspaceModes=nullptr;
    QJsonObject initialWorkflowDocument;
    ProtocolDebugPage *httpPage=nullptr,*webSocketPage=nullptr;
    PortBridgePage* bridgePage=nullptr;
    ui::ModbusWorkbenchPage* modbusPage=nullptr;
    ui::MqttWorkbenchPage* mqttPage=nullptr;
    LocalMcpBridge* mcpBridge=nullptr;
    QPushButton* workspaceModeButtons[6]{};
    int workspaceMode=0;
    SessionController* rootController=nullptr;
    struct SessionTabState {
        std::shared_ptr<SessionController> ownedBase;
        SessionController* c=nullptr;
        SessionController *parkedController=nullptr,*browseController=nullptr;
        int profileIndex=0,parkedProfile=-1;
        RecordModel *model=nullptr,*parkedModel=nullptr;
        QTextDocument *streamDoc=nullptr,*parkedDocument=nullptr;
        std::uint64_t lastDisplaySequence=0,streamOmittedCharacters=0;
        std::uint64_t parkedOrdinal=0,parkedOmitted=0;
        QString parkedError,bannerText;
        int textFormatIdx=0,parkedTextFormat=0;
        Command composer,parkedComposer;
        QString recordDir,parkedRecordDirectory;
        int recRot=1024,recDur=0,recQueue=128;
        int parkedRotation=0,parkedDuration=0,parkedRecordQueue=0;
    };
    std::vector<SessionTabState> sessionTabs;
    int currentSessionTab=0;
    QTabBar* sessionTabBar=nullptr;
    QToolButton* addSessionTabBtn=nullptr;
    QComboBox* projectSelector=nullptr;
    QPushButton* newProjectButton=nullptr;
    QToolButton* projectMenuButton=nullptr;
    QAction* deleteProjectAction=nullptr;
    QListWidget *profileList=nullptr,*commandList=nullptr,*captureList=nullptr,*autoReplyList=nullptr;
    QCheckBox *autoReplyMasterCheck=nullptr,*tcpKeepAliveCheck=nullptr,*autoReconnectCheck=nullptr;
    QSpinBox* reconnectIntervalSpin=nullptr;
    QLineEdit* multicastGroupEdit=nullptr;
    QWidget* tcpOptionsWidget=nullptr;
    QFormLayout* tcpOptionsForm=nullptr;
    QLabel* autoReplyCountLabel=nullptr;
    design::ProfilePicker* profilePicker=nullptr;
    QMenu* profilesPopup=nullptr;
    QLineEdit* profileSearch=nullptr;
    QLabel* noProfileMatches=nullptr;
    QPushButton* returnActiveProfile=nullptr;
    QWidget *connectionFields=nullptr,*serialFields=nullptr,*framingWidget=nullptr,*remoteFields=nullptr,*localFields=nullptr,*recordFields=nullptr,*sendFields=nullptr,*periodicFields=nullptr;
    QComboBox *localAddress=nullptr,*serialPort=nullptr,*baud=nullptr,*dataBits=nullptr,*parity=nullptr,*stopBits=nullptr,*flow=nullptr,*framingMode=nullptr,*sendFormat=nullptr,*encoding=nullptr,*eol=nullptr,*checksumCombo=nullptr,*filterKind=nullptr,*displayFormat=nullptr,*receiveEncoding=nullptr,*clientTarget=nullptr,*historyBox=nullptr,*quickBox=nullptr;
    QLineEdit *remoteAddress=nullptr,*framingDelimiter=nullptr,*filter=nullptr,*recordDirectory=nullptr;
    QSpinBox *localPort=nullptr,*remotePort=nullptr,*framingTimeout=nullptr,*timeout=nullptr,*rxBuffer=nullptr,*txBuffer=nullptr,*sendQueue=nullptr,*seqOffset=nullptr,*seqWindow=nullptr,*interval=nullptr,*count=nullptr,*rotation=nullptr,*duration=nullptr,*recordQueue=nullptr;
    QCheckBox *dtrCheck=nullptr,*rtsCheck=nullptr,*udpBroadcastCheck=nullptr,*sequence=nullptr,*seqBigEndian=nullptr,*high=nullptr,*paused=nullptr,*pureStream=nullptr,*autoScroll=nullptr,*periodic=nullptr,*broadcast=nullptr;
    QPushButton *connectButton=nullptr,*sendButton=nullptr,*recordButton=nullptr,*disconnectClient=nullptr,*themeButton=nullptr;
    QToolButton *toggleMetrics=nullptr,*toggleInspector=nullptr;
    bool metricsExpanded=false;
    QListWidget* quickDrawerList=nullptr;
    QComboBox *quickGroupFilter=nullptr,*commandGroupFilter=nullptr;
    QLineEdit *quickVarsInput=nullptr,*commandSearchInput=nullptr;
    QPushButton* renameCommandGroupButton=nullptr;
    QSet<QString> collapsedQuickGroups;
    QString selectedQuickGroup,selectedCommandGroup;
    QCheckBox *quickSelectAll=nullptr,*quickBatchLoop=nullptr;
    QPushButton *quickBatchRunButton=nullptr,*quickBatchScriptButton=nullptr;
    QLabel* quickBatchStatus=nullptr;
    QTimer* batchSendTimer=nullptr;
    struct BatchQueueItem {
        bool isDelay=false;
        int delayMs=0;
        Command cmd;
    };
    QVector<BatchQueueItem> batchQueue;
    int batchQueuePos=0;
    bool batchRunning=false;
    bool batchLooping=false;
    int batchRoundsDone=0;
    ui::BatchScriptDialogResult lastBatchScript;
    ui::ProtocolParserPanel* parserPanel=nullptr;
    AnalysisPipeline analysisPipeline;
    ui::WaveformPlotWidget* waveformPlot=nullptr;
    ui::AnsiSgrParser ansiParser;
    QCheckBox* interactiveShell=nullptr;
    std::unique_ptr<ui::SerialHotplugEventFilter> serialHotplugFilter;
    FileTransferEngine* fileTransfer=nullptr;
    QPushButton *sendFileButton=nullptr,*fileTransferCancel=nullptr;
    QWidget* fileTransferBar=nullptr;
    QLabel* fileTransferStatus=nullptr;
    QProgressBar* fileTransferProgress=nullptr;
    QPlainTextEdit *sendInput=nullptr,*byteView=nullptr,*byteOffsets=nullptr,*byteAscii=nullptr,*byteUtf8=nullptr,*byteGbk=nullptr,*streamView=nullptr;
    QLabel *byteRange=nullptr,*txRate=nullptr,*headerScope=nullptr,*inlineStats=nullptr,*modemStatus=nullptr;
    QLabel *title=nullptr,*state=nullptr,*endpoint=nullptr,*connectionError=nullptr,*validation=nullptr,*byteSummary=nullptr,*notice=nullptr,*banner=nullptr,*diagnostics=nullptr,*queueStatus=nullptr,*capacity=nullptr,*storage=nullptr,*footer=nullptr,*rxMetric=nullptr,*ppsMetric=nullptr,*lossMetric=nullptr,*recordMetric=nullptr,*retained=nullptr;
    QTableView* table=nullptr;
    RecordModel* model=nullptr;
    RecordFilter* proxy=nullptr;
    Trend* trend=nullptr;
    QTabWidget* dataTabs=nullptr;
    QTimer* timer=nullptr;
    QElapsedTimer metricsClock;
    QByteArray payload;
    bool payloadValid=false;
    struct ExportJob : detail::BackgroundCompletion {
        std::atomic<bool> cancel{false};
        std::atomic<std::uint64_t> processed{0},total{0};
        QString output,error;
        bool success=false;
    };
    std::shared_ptr<ExportJob> exportJob;
    detail::BackgroundWorker exportWorker;
    QProgressBar* exportProgress=nullptr;
    QLabel* exportStatus=nullptr;
    QPushButton *cancelExport=nullptr,*exportCaptureButton=nullptr,*openCaptureButton=nullptr,*sampleExportButton=nullptr,*cancelSamples=nullptr;
    std::shared_ptr<ExportJob> sampleJob;
    detail::BackgroundWorker sampleWorker;
    struct StorageJob : detail::BackgroundCompletion {
        std::atomic<bool> cancel{false};
        QString requestedPath,result;
    };
    std::shared_ptr<StorageJob> storageJob;
    detail::BackgroundWorker storageWorker;
    QString pendingStoragePath;
    QString storageResultPath;
    QStringList captureSignature;
    std::shared_ptr<ExportJob> deleteJob;
    detail::BackgroundWorker deleteWorker;
    struct ReplayJob : detail::BackgroundCompletion {
        std::atomic<bool> cancel{false};
        std::atomic<std::uint64_t> bytesDone{0}, bytesTotal{0}, totalSamples{0}, totalFrames{0};
        std::mutex chunkMutex;
        std::deque<AnalysisBatch> pendingChunks;
        QString fileName, error;
        CaptureReadSummary summary;
        bool success=false;
    };
    std::shared_ptr<ReplayJob> replayJob;
    detail::BackgroundWorker replayWorker;


    explicit Impl(MainWindow* owner, SessionController* controller) : QObject(owner),q(owner),c(controller),rootController(controller) {
        QString error; profiles=loadProfiles(&error); QString startupError=error;
        if(!error.isEmpty())corruptedAssets.insert(QStringLiteral("profiles.json"));
        const auto activeProjDir=workspaceProjectDirectory(activeWorkspaceProjectId());
        if(!QFileInfo::exists(QDir(activeProjDir).filePath("profiles.json"))) {
            for(auto& profile:profiles) {
                profile.localAddress = profile.kind == TransportKind::TcpClient ? "0.0.0.0" : "127.0.0.1";
                if (profile.kind == TransportKind::TcpClient) profile.localPort = 0;
                profile.name=toStd(transportText(profile.kind)+QStringLiteral(" 调试"));
            }
        }
        error.clear(); commands=loadCommands(&error); if (!error.isEmpty()) { corruptedAssets.insert(QStringLiteral("commands.json")); startupError += '\n'+error; }
        error.clear(); autoReplyRules=loadAutoReplyRules(&error); if (!error.isEmpty()) { corruptedAssets.insert(QStringLiteral("autoreply.json")); startupError += '\n'+error; }
        error.clear(); parserRules=loadProtocolParserRules(&error); if (!error.isEmpty()) { corruptedAssets.insert(QStringLiteral("parser-rules.json")); startupError += '\n'+error; }
        batchSendTimer=new QTimer(this); batchSendTimer->setSingleShot(true);
        QObject::connect(batchSendTimer,&QTimer::timeout,q,[this]{stepBatchSend();});
        fileTransfer=new FileTransferEngine(this);
        fileTransfer->setOnProgress([this](const FileTransferProgress& p){onFileTransferProgress(p);});
        mcpBridge=new LocalMcpBridge(this);
        setupLocalMcpHandlers();
        if (profiles.isEmpty()) {
            for (auto kind : {TransportKind::Udp,TransportKind::Serial,TransportKind::TcpClient,TransportKind::TcpServer}) {
                ConnectionConfig cfg; cfg.kind=kind; cfg.name=toStd(transportText(kind)+QStringLiteral(" 调试"));
                cfg.localAddress = kind == TransportKind::TcpClient ? "0.0.0.0" : "127.0.0.1";
                if (kind == TransportKind::TcpClient) { cfg.localPort = 0; cfg.remotePort = 9000; }
                profiles.push_back(cfg);
            }
        }
        if(QApplication::style()->objectName()!=QStringLiteral("fusion")) QApplication::setStyle(QStyleFactory::create("Fusion"));
        build();
        refreshProfiles(); refreshCommands(); refreshAutoReplyRules(); refreshParserRules(); enumerate();
        profileIndex=std::clamp(settings.value("ui/profile",0).toInt(),0,int(profiles.size())-1);
        {const QSignalBlocker block(profileList);profileList->setCurrentRow(profileIndex);}
        activateProfile(profileIndex);
        initPrimarySessionTab();
        autoScroll->setChecked(settings.value("ui/autoScroll",true).toBool());
        displayFormat->setCurrentIndex(settings.value("ui/displayFormat",0).toInt()==1?1:0);
        high->setChecked(settings.value("ui/highSpeed",false).toBool());
        interval->setValue(settings.value("send/interval",1000).toInt());
        count->setValue(settings.value("send/count",10).toInt());
        periodic->setChecked(false);
        dark=settings.value("ui/dark",true).toBool(); applyTheme();
        q->resize(1440,960); q->setMinimumSize(1100,760);
        if (settings.contains("ui/geometry")) q->restoreGeometry(settings.value("ui/geometry").toByteArray());
        if (settings.contains("ui/size")) q->resize(settings.value("ui/size").toSize());
        if (settings.contains("ui/shell")) shell->restoreState(settings.value("ui/shell").toByteArray());
        if (settings.contains("ui/data")) dataSplitter->restoreState(settings.value("ui/data").toByteArray());
        if(settings.contains("ui/workspaceSplit"))workspaceSplitter->restoreState(settings.value("ui/workspaceSplit").toByteArray());
        else QTimer::singleShot(0,this,[this]{workspaceSplitter->setSizes({480,260});});
        connectController(c);
        c->setAutoReplyRules(autoReplyRules);
        refreshProjectSelector();
        if(activeWorkspaceProjectId()!=QStringLiteral("default")){
            const auto wb=loadProjectWorkbenchState();
            if(wb.valid)applyWorkbenchSnapshot(wb);
            if(workflowPage){
                workflowPage->refreshProjectContext(true);
                initialWorkflowDocument=workflowPage->document().toJson();
            }
        }
        timer=named(new QTimer(q),"uiSnapshotTimer"); timer->setInterval(50);
        QObject::connect(timer,&QTimer::timeout,q,[this]{ snapshot(false); }); timer->start();
        q->installEventFilter(this);
        q->findChild<QWidget*>("workspacePage")->installEventFilter(this);
        if(streamView)streamView->installEventFilter(this);
        serialHotplugFilter=std::make_unique<ui::SerialHotplugEventFilter>(this,[this]{
            enumerate();
            if(modbusPage)modbusPage->refreshSerialPorts();
        });
        if(qApp)qApp->installNativeEventFilter(serialHotplugFilter.get());
        refreshDensity();
        updateState(); snapshot(); if (!startupError.trimmed().isEmpty()) showError(startupError.trimmed());
    }
    bool shouldShowMetrics() const {
        return metricsExpanded && q->height() >= 760 && !expandComposer->isChecked();
    }
    void refreshDensity() {
        const bool detailed=shouldShowMetrics();
        if(trendPanel->isHidden()==detailed)trendPanel->setVisible(detailed);
        auto* metrics=q->findChild<QWidget*>("metricsContainer");
        if(metrics->isHidden()==detailed)metrics->setVisible(detailed);
        if(inlineStats&&inlineStats->isHidden()!=detailed)inlineStats->setVisible(!detailed);
        auto* heading=q->findChild<QWidget*>("rawSessionHeading")->layout();
        const bool roomy=q->height()>=850;
        const QMargins headingInset(18,roomy?8:4,18,roomy?8:4);
        if(heading->contentsMargins()!=headingInset)heading->setContentsMargins(headingInset);
        auto* titles=q->findChild<QVBoxLayout*>("rawSessionTitles");
        if(titles->spacing()!=(roomy?3:2))titles->setSpacing(roomy?3:2);
        auto* composer=q->findChild<QWidget*>("composer")->layout();
        const QMargins composerInset(18,roomy?7:4,18,roomy?6:4);
        if(composer->contentsMargins()!=composerInset)composer->setContentsMargins(composerInset);
        auto* body=q->findChild<QVBoxLayout*>("rawComposerBody");
        if(body->spacing()!=(roomy?6:4))body->setSpacing(roomy?6:4);
    }
    void reflowWorkspace() {
        refreshDensity();
        auto* workspace=q->findChild<QWidget*>("workspacePage");
        workspace->layout()->invalidate();
        workspace->layout()->setGeometry(workspace->rect());
        workspaceSplitter->refresh();
    }
    bool workspaceReflowPending=false;
    void scheduleWorkspaceReflow() {
        if(workspaceReflowPending)return;
        workspaceReflowPending=true;
        QTimer::singleShot(0,this,[this]{
            workspaceReflowPending=false;
            reflowWorkspace();
        });
    }
    bool eventFilter(QObject* watched,QEvent* event) override {
        if(watched==streamView&&event->type()==QEvent::KeyPress&&interactiveShell&&interactiveShell->isChecked()){
            if(handleInteractiveShellKey(static_cast<QKeyEvent*>(event)))return true;
        }
        auto* workspace=q->findChild<QWidget*>("workspacePage");
        if(watched==workspace&&event->type()==QEvent::Paint&&workspaceSplitter){
            auto* composer=q->findChild<QWidget*>("composer");
            // Windows may constrain a resize after the normal layout pass.
            // Repair stale allocation before painting any child controls.
            const bool overflow=!workspaceSplitter->rect().contains(composer->geometry());
            const bool staleDensity=q->findChild<QWidget*>("metricsContainer")->isHidden()==shouldShowMetrics();
            if(overflow||staleDensity)reflowWorkspace();
        }
        if(watched==q&&(event->type()==QEvent::Resize||event->type()==QEvent::LayoutRequest)&&trendPanel)
            refreshDensity();
        if((watched==q&&event->type()==QEvent::Resize)||
           (watched==q->findChild<QWidget*>("workspacePage")&&(event->type()==QEvent::Show||event->type()==QEvent::Resize)))
            scheduleWorkspaceReflow();
        return QObject::eventFilter(watched,event);
    }
    ~Impl() {
        q->removeEventFilter(this);
        if(qApp&&serialHotplugFilter)qApp->removeNativeEventFilter(serialHotplugFilter.get());
        timer->stop();
        if(fileTransfer)fileTransfer->cancel();
        if(mcpBridge)mcpBridge->stop();
        if(modbusPage)modbusPage->stopAll();
        if(mqttPage)mqttPage->stopAll();
        if(exportJob)exportJob->cancel.store(true,std::memory_order_relaxed);
        exportWorker.stop(std::chrono::seconds(1));
        if(sampleJob)sampleJob->cancel.store(true,std::memory_order_relaxed);
        if(storageJob)storageJob->cancel.store(true,std::memory_order_relaxed);
        if(deleteJob)deleteJob->cancel.store(true,std::memory_order_relaxed);
        if(replayJob)replayJob->cancel.store(true,std::memory_order_relaxed);
        deleteWorker.stop(std::chrono::seconds(1));
        replayWorker.stop(std::chrono::seconds(1));
        sampleWorker.stop(std::chrono::seconds(1));
        storageWorker.stop(std::chrono::seconds(1));
        if(bridgePage)bridgePage->stopBridge();
        if(httpPage){httpPage->session()->cancel();httpPage->backendApiSession()->cancel();httpPage->authenticationSession()->cancel();}
        if(webSocketPage)webSocketPage->session()->cancel();
        if(workflowPage)workflowPage->runner()->stop();
        saveCurrentTabState();
        if(activeWorkspaceProjectId()!=QStringLiteral("default")){
            saveProjectWorkbenchState(captureWorkbenchSnapshot());
        }
        for(auto& tab:sessionTabs){
            if(tab.parkedController){tab.parkedController->stopPeriodic();tab.parkedController->stopRecording();tab.parkedController->stop();}
            if(tab.c){tab.c->stopPeriodic();tab.c->stopRecording();tab.c->stop();}
        }
        if(parkedController)parkedController->stop();
        c = rootController;
        stopBatchSend();
        analysisPipeline.detach();
        c->stopPeriodic(); c->stopRecording(); c->stop();
        QString error;
        ConnectionConfig cfg; if (readConfig(&cfg,&error) && profileIndex >= 0 && profileIndex < profiles.size()) profiles[profileIndex]=cfg;
        if (!corruptedAssets.contains(QStringLiteral("profiles.json"))) saveProfiles(profiles,&error);
        if (!corruptedAssets.contains(QStringLiteral("commands.json"))) saveCommands(commands,&error);
        if (!corruptedAssets.contains(QStringLiteral("autoreply.json"))) saveAutoReplyRules(autoReplyRules,&error);
        if (!corruptedAssets.contains(QStringLiteral("parser-rules.json"))) saveProtocolParserRules(parserRules,&error);
        sessionTabs.clear();
        settings.setValue("ui/profile",profileIndex); settings.setValue("ui/dark",dark);
        settings.setValue("ui/geometry",q->saveGeometry()); settings.setValue("ui/size",q->size()); settings.setValue("ui/shell",q->findChild<QWidget*>("connectionSidebar")->isHidden()&&!communicationShellState.isEmpty()?communicationShellState:shell->saveState()); settings.setValue("ui/data",dataSplitter->saveState());
        if(expandComposer->isChecked())setComposerExpanded(false);
        settings.setValue("ui/workspaceSplit",workspaceSplitter->saveState());
        settings.setValue("capture/directory",recordDirectory->text()); settings.setValue("capture/rotation",rotation->value()); settings.setValue("capture/duration",duration->value());
        settings.setValue("capture/queueMiB",recordQueue->value());
        settings.setValue("ui/autoScroll",autoScroll->isChecked()); settings.setValue("ui/displayFormat",displayFormat->currentIndex()); settings.setValue("ui/highSpeed",high->isChecked());
        settings.setValue("send/interval",interval->value()); settings.setValue("send/count",count->value());
        settings.sync();
    }
    bool prepareManualProtocol(ProtocolDebugSession* target,QString* error);
    bool prepareWorkflowRun(const WorkflowDocument& document,QString* error);
    void synchronizeWorkflowResource();
    bool workflowOwnsUi() const { return workflowPage&&workflowPage->runner()->active(); }
    bool protectWorkflowProfiles(bool wholeList=false) {
        if(!workflowOwnsUi())return false;
        const auto selected=workflowConnectionConfigToJson(profiles[profileIndex]);
        const bool reserved=workflowPage->runner()->usesSession(activityController())&&profileIndex==(parkedController?parkedProfile:profileIndex);
        const bool planned=std::any_of(workflowOwnedConfigs.begin(),workflowOwnedConfigs.end(),[&](const ConnectionConfig& config){return workflowConnectionConfigToJson(config)==selected;});
        if(!wholeList&&!reserved&&!planned)return false;
        showError(QStringLiteral("工作流运行中，不能修改其活动或预留方案；可继续浏览、编辑其他方案，或停止流程后导入。"));return true;
    }
    SessionController* activityController() const { return parkedController?parkedController:c; }
    void build();
    QWidget* buildSidebar();
    QWidget* buildManualWorkspace();
    QWidget* buildWorkspace();
    QWidget* buildInspector();
    QWidget* buildComposer();
    void setComposerExpanded(bool expanded){
        q->findChild<QWidget*>("metricsContainer")->setVisible(metricsExpanded&&q->height()>=760&&!expanded);
        q->findChild<QWidget*>("workspacePage")->layout()->activate();
        trendPanel->setVisible(metricsExpanded&&q->height()>=760&&!expanded);
        if(inlineStats)inlineStats->setVisible(!(metricsExpanded&&q->height()>=760&&!expanded));
        if(expanded){composerSplitSizes=workspaceSplitter->sizes();workspaceSplitter->setSizes({0,workspaceSplitter->height()});}
        else workspaceSplitter->setSizes(composerSplitSizes.isEmpty()?QList<int>{480,260}:composerSplitSizes);
        expandComposer->setText(expanded?QStringLiteral("收起编辑"):QStringLiteral("展开编辑"));
        expandComposer->setArrowType(expanded?Qt::DownArrow:Qt::UpArrow);
        sendInput->setFocus();
    }
    QWidget* buildCommands();
    QWidget* buildCaptures();
    void enumerate();
    QString selectedSerialPortName() const;
    bool handleInteractiveShellKey(QKeyEvent* ke);
    void openFileTransferDialog();
    void onFileTransferProgress(const FileTransferProgress& p);
    void setupLocalMcpHandlers();
    void openLocalMcpBridgeDialog();
    void applyTheme();
    void applyConfig(const ConnectionConfig&);
    bool readConfig(ConnectionConfig*,QString*) const;
    void refreshProfiles();
    void filterProfiles(){
        const auto query=profileSearch->text().trimmed();int visible=0;
        for(int i=0;i<profileList->count();++i){auto* item=profileList->item(i);const bool match=item->toolTip().contains(query,Qt::CaseInsensitive);item->setHidden(!match);if(match)++visible;}
        noProfileMatches->setVisible(!visible);profileList->setVisible(visible>0);profileList->setFixedHeight(std::clamp(visible,1,6)*64);
        profileList->parentWidget()->layout()->activate();
        // QMenu caches widget-action size hints; result-count changes invalidate them.
        if(!profilesPopup->actions().isEmpty())profilesPopup->actions().first()->setData(visible);
        if(profilesPopup->isVisible())profilesPopup->adjustSize();
    }
    void updateProfilePicker(){
        if(profileIndex<0||profileIndex>=profileList->count())return;
        const auto* selected=profileList->item(profileIndex);ConnectionConfig cfg=profiles[profileIndex];QString error;readConfig(&cfg,&error);
        const bool active=selected->data(Qt::UserRole+1).toBool();
        const auto shownLocal=active&&cfg.kind!=TransportKind::TcpClient?c->localEndpoint():Endpoint{cfg.localAddress,cfg.localPort};
        const auto detail=cfg.kind==TransportKind::Serial?QStringLiteral("%1 · %2 baud").arg(cfg.serialPort.empty()?QStringLiteral("端口未选择"):fromStd(cfg.serialPort)).arg(cfg.baudRate):transportText(cfg.kind)+QStringLiteral(" · ")+endpointText(cfg.kind==TransportKind::TcpClient?Endpoint{cfg.remoteAddress,cfg.remotePort}:shownLocal);
        profilePicker->profile(fromStd(cfg.name),detail,int(cfg.kind),active);
        const bool background=parkedController&&(parkedController->connected()||parkedController->connecting());returnActiveProfile->setVisible(background);
        if(background){const auto text=QStringLiteral("●  返回运行方案 · %1").arg(fromStd(profiles[parkedProfile].name));returnActiveProfile->setText(returnActiveProfile->fontMetrics().elidedText(text,Qt::ElideRight,std::max(60,profilePicker->width()-20)));returnActiveProfile->setToolTip(text+'\n'+endpointText(parkedController->localEndpoint()));}
    }
    void selectProfile(int);
    void activateProfile(int,bool preserve=false);
    void connectController(SessionController* controller) {
        for(auto signal:{&SessionController::stateChanged,&SessionController::clientsChanged,&SessionController::periodicChanged,&SessionController::recordingChanged})QObject::connect(controller,signal,this,[this]{stateDirty=true;});
        QObject::connect(controller,&SessionController::errorOccurred,this,[this,controller](const QString& error){if(controller==c)showError(error);else if(controller==parkedController)parkedError=error;});
    }
    void restoreParked();
    QColor textInk(Direction direction) const {return direction==Direction::Receive?QColor(dark?"#68ED9D":"#116B35"):direction==Direction::Transmit?QColor(dark?"#FFAD5C":"#9A4300"):design::soft::colors(dark).muted;}
    QColor textFill(Direction direction) const {return QColor(direction==Direction::Receive?(dark?"#142C20":"#E5F5EA"):direction==Direction::Transmit?(dark?"#392817":"#FFF0DD"):(dark?"#171c1f":"#ffffff"));}
    void recolorText();
    void renderTextPreview();
    void appendTextSegments(std::deque<RecordModel::TextSegment> segments);
    void editProfile(bool add);
    void persistProfiles();
    void refreshCommands();
    void editCommand(bool add);
    void loadCommand(const Command&);
    void sendCommandDirect(const Command&);
    void persistCommands();
    void refreshAutoReplyRules();
    void editAutoReplyRule(bool add);
    void syncAutoReplyToControllers();
    void startBatchCheckedCommands();
    void startBatchGroupCommands(const QString& groupKey);
    int selectedCommandIndex() const;
    void startBatchScriptRunner();
    void stopBatchSend(const QString& reason = {});
    void stepBatchSend();
    void updateBatchControls();
    void refreshParserRules();
    void editParserRule(bool add, int row = -1);
    void feedParserRecords(const std::vector<DataRecord>& records);
    void updateSelectedRecordParserBreakdown(const DataRecord* r);
    void clearParserLiveBoard();
    void applyAnalysisBatch(const AnalysisBatch& batch);
    void replayCaptureInWorkbench(const QString& capturePath);
    void cancelReplayJob();
    void pollReplay();
    void startCurrentProfileSession(const ConnectionConfig& cfg);
    void bindModelSignals(RecordModel* m);
    void initPrimarySessionTab();
    void saveCurrentTabState();
    void loadTabState(int index);
    void addSessionTab(int preferredProfile = -1);
    void closeSessionTab(int index);
    void refreshSessionTabs();
    void pumpBackgroundTabs();
    QVector<QPair<QString, SessionController*>> collectActiveSessions();
    void refreshProjectSelector();
    LiveWorkspaceStateInput buildLiveWorkspaceStateInput();
    WorkbenchStateSnapshot captureWorkbenchSnapshot();
    void applyWorkbenchSnapshot(const WorkbenchStateSnapshot& snap);
    bool switchToProject(const QString& targetProjectId, bool confirmActive = true);
    void validateSend();
    void send();
    void updateState();
    void navigate(int index);
    void updateTargetState();
    void snapshot(bool forceMetrics=true);
    void revealByteText(){const auto ordinal=inspectedOrdinal;QTimer::singleShot(0,this,[this,ordinal]{if(ordinal&&ordinal==inspectedOrdinal&&q->findChild<QTabWidget*>("byteFormatTabs")->currentIndex()==2){auto* scroll=q->findChild<QScrollArea*>("byteDetailsScroll");scroll->widget()->layout()->activate();scroll->verticalScrollBar()->setValue(byteUtf8->mapTo(scroll->widget(),QPoint()).y()-8);}});}
    void inspect();
    void toggleRecording();
    void updateStorage();
    void pollStorage();
    void exportSamples();
    void pollSamples();
    void refreshCaptures(bool rescan=false);
    void deleteCapture(const QString& path);
    void pollDelete();
    void beginCaptureExport(const QString& input,const QString& output);
    void pollExport();
    void showError(const QString& e) { banner->setText(e); banner->show(); q->statusBar()->showMessage(e,10000); }
};

void MainWindow::Impl::build() {
    q->setWindowTitle(QStringLiteral("PortBridge · 通信调试工作台")); q->setObjectName("mainWindow");
    auto* central=new QWidget;auto* outer=new QVBoxLayout(central);outer->setContentsMargins(0,0,0,0);outer->setSpacing(0);
    auto* header=named(new QWidget,"appHeader");header->setFixedHeight(48);auto* nav=new QHBoxLayout(header);nav->setContentsMargins(16,0,18,0);nav->setSpacing(0);
    auto* mark=named(new QLabel,"brandMark");mark->setFixedSize(26,26);nav->addWidget(mark);nav->addSpacing(8);
    auto* brand=label(QStringLiteral("PortBridge"),"brandLabel");nav->addWidget(brand);nav->addSpacing(18);
    auto* version=label(QStringLiteral("/  LAB"),"brandVersion");version->setProperty("muted",true);version->hide();nav->addWidget(version);
    const QString names[]={QStringLiteral("调试工作台"),QStringLiteral("采集文件"),QStringLiteral("命令库"),QStringLiteral("工作流")};
    const char* ids[]={"workspaceNavigation","capturesNavigation","commandsNavigation","workflowNavigation"};
    for(int i=0;i<4;++i){auto* b=button(names[i],ids[i]);b->setCheckable(true);b->setProperty("navigation",true);b->setFixedHeight(48);navigation[i]=b;nav->addWidget(b);if(i!=3)nav->addSpacing(10);QObject::connect(b,&QPushButton::clicked,q,[this,i]{navigate(i);});}
    nav->addSpacing(14);
    auto* projDiv=named(new QFrame,"headerProjectDivider");projDiv->setFixedSize(1,18);projDiv->setStyleSheet(QStringLiteral("background:rgba(128,140,150,0.35);border:0;"));nav->addWidget(projDiv);
    nav->addSpacing(10);
    auto* projCaption=label(QStringLiteral("工程"),"projectHeaderCaption");projCaption->setProperty("muted",true);projCaption->setProperty("small",true);nav->addWidget(projCaption);nav->addSpacing(6);
    projectSelector=named(new QComboBox,"projectSelector");projectSelector->setAccessibleName(QStringLiteral("切换联调工程"));projectSelector->setMinimumWidth(115);projectSelector->setMaximumWidth(185);projectSelector->setFixedHeight(28);
    projectSelector->setToolTip(QStringLiteral("切换当前联调工程（自动保存并恢复专属连接方案、多会话标签、收发编码/CRC、快捷指令、自动应答与工作流）"));
    nav->addWidget(projectSelector);nav->addSpacing(6);
    newProjectButton=button(QStringLiteral("+ 新建工程"),"newProjectButton");newProjectButton->setFixedHeight(28);newProjectButton->setToolTip(QStringLiteral("从 Modbus / MCU / AT / 物联网网关蓝图新建独立联调工程"));
    nav->addWidget(newProjectButton);nav->addSpacing(4);
    projectMenuButton=named(new QToolButton,"projectMenuButton");projectMenuButton->setText(QStringLiteral("工程管理"));projectMenuButton->setFixedHeight(28);projectMenuButton->setPopupMode(QToolButton::InstantPopup);
    projectMenuButton->setToolTip(QStringLiteral("保存工程现场、公共变量、克隆或导入导出 .pbproj.json 工程包"));
    auto* projMenu=new QMenu(projectMenuButton);
    auto* openHubAct=projMenu->addAction(QStringLiteral("工程管理中心…"));openHubAct->setObjectName("openProjectHubAction");
    auto* saveLiveAsNewAct=projMenu->addAction(QStringLiteral("将当前工作台现场存为新工程…"));saveLiveAsNewAct->setObjectName("saveLiveAsNewProjectAction");
    projMenu->addSeparator();
    auto* saveSnapAct=projMenu->addAction(QStringLiteral("保存当前工作台现场"));saveSnapAct->setObjectName("saveProjectSnapshotAction");
    auto* editMetaAct=projMenu->addAction(QStringLiteral("工程信息与公共变量…"));editMetaAct->setObjectName("editProjectMetaAction");
    auto* cloneProjAct=projMenu->addAction(QStringLiteral("克隆当前工程…"));cloneProjAct->setObjectName("cloneProjectAction");
    projMenu->addSeparator();
    auto* exportProjAct=projMenu->addAction(QStringLiteral("导出单文件工程包 (.pbproj.json)…"));exportProjAct->setObjectName("exportProjectBundleAction");
    auto* importProjAct=projMenu->addAction(QStringLiteral("导入单文件工程包 (.pbproj.json)…"));importProjAct->setObjectName("importProjectBundleAction");
    projMenu->addSeparator();
    deleteProjectAction=projMenu->addAction(QStringLiteral("删除当前工程…"));deleteProjectAction->setObjectName("deleteProjectAction");
    projectMenuButton->setMenu(projMenu);
    nav->addWidget(projectMenuButton);
    nav->addStretch();headerScope=label(QStringLiteral("空闲 · 本地就绪"),"headerScope");headerScope->setProperty("muted",true);nav->addWidget(headerScope);nav->addSpacing(14);
    auto* menu=named(new QToolButton,"operationsMenu");menu->setToolTip(QStringLiteral("操作与快捷键"));menu->setAccessibleName(menu->toolTip());menu->setProperty("iconOnly",true);menu->setFixedSize(28,28);menu->setPopupMode(QToolButton::InstantPopup);nav->addWidget(menu);nav->addSpacing(6);
    themeButton=button(QStringLiteral("浅色主题"),"themeButton");themeButton->setFixedSize(28,28);themeButton->setProperty("iconOnly",true);nav->addWidget(themeButton);outer->addWidget(header);
    auto* body=new QWidget;auto* bodyLayout=new QHBoxLayout(body);bodyLayout->setContentsMargins(0,0,0,0);bodyLayout->setSpacing(0);
    auto* rail=named(new QWidget,"activityRail");rail->setFixedWidth(54);auto* rl=new QVBoxLayout(rail);rl->setContentsMargins(9,16,9,14);rl->setSpacing(15);
    for(int i=0;i<4;++i){auto* b=button(names[i],("railNavigation"+QByteArray::number(i)).constData());b->setText({});b->setToolTip(names[i]);b->setCheckable(true);b->setProperty("rail",true);b->setFixedSize(36,36);b->setIconSize(QSize(20,20));railNavigation[i]=b;rl->addWidget(b);QObject::connect(b,&QPushButton::clicked,q,[this,i]{navigate(i);});}
    rl->addStretch();auto* avatar=label(QStringLiteral("PB"),"railAvatar");avatar->setAlignment(Qt::AlignCenter);avatar->setFixedSize(28,28);rl->addWidget(avatar,0,Qt::AlignHCenter);rail->hide();bodyLayout->addWidget(rail);
    shell=named(new QSplitter(Qt::Horizontal),"mainSplitter");shell->setHandleWidth(1);shell->addWidget(buildSidebar());
    pages=named(new QStackedWidget,"mainPages");pages->addWidget(buildManualWorkspace());pages->addWidget(buildCaptures());pages->addWidget(buildCommands());
    workflowPage=new WorkflowPage(q);initialWorkflowDocument=workflowPage->document().toJson();pages->addWidget(workflowPage);
    workflowPage->setSessionProvider([this]{return activityController();});
    workflowPage->setNamedSessionProvider([this](const QString& handle)->SessionController*{
        const QString h=handle.trimmed();
        if(h.isEmpty()||h==QStringLiteral("default"))return activityController();
        if(h.startsWith(QStringLiteral("tab"),Qt::CaseInsensitive)){
            bool ok=false;const int num=h.mid(3).toInt(&ok);
            if(ok&&num>=1&&num<=int(sessionTabs.size())){
                const int idx=num-1;
                if(idx==currentSessionTab)return parkedController?parkedController:c;
                auto& tab=sessionTabs[std::size_t(idx)];
                return tab.parkedController?tab.parkedController:tab.c;
            }
        }
        const auto activeList=collectActiveSessions();
        for(const auto& item:activeList){
            if(item.second&&QString::fromStdString(item.second->config().name)==h)return item.second;
        }
        return nullptr;
    });
    workflowPage->setNamedSessionsListingProvider([this]{
        QStringList handles{QStringLiteral("default")};
        for(int i=0;i<int(sessionTabs.size());++i)
            handles.append(QStringLiteral("tab%1").arg(i+1));
        return handles;
    });
    workflowPage->setProfilesProvider([this]{return profiles;});
    workflowPage->setRunPreparation([this](const WorkflowDocument& document,QString* error){return prepareWorkflowRun(document,error);});
    workflowPage->setProjectSwitchCallback([this](const QString& projectId){return switchToProject(projectId);});
    workflowPage->setNewProjectCallback([this]{newProjectButton->click();});
    QObject::connect(projectSelector,&QComboBox::currentIndexChanged,q,[this](int idx){
        if(loading||idx<0)return;
        const QString targetId=projectSelector->itemData(idx).toString();
        if(!targetId.isEmpty()&&targetId!=activeWorkspaceProjectId()){
            if(!switchToProject(targetId))refreshProjectSelector();
        }
    });
    QObject::connect(newProjectButton,&QPushButton::clicked,q,[this]{
        QString why;
        auto created=projectUi::showNewProjectWizard(q,&why,[this]{return buildLiveWorkspaceStateInput();},0);
        if(created)switchToProject(created->id);
        else if(!why.isEmpty())showError(why);
    });
    QObject::connect(openHubAct,&QAction::triggered,q,[this]{
        projectUi::showProjectManagerDialog(
            q,
            [this](const QString& id){return switchToProject(id);},
            [this]{return buildLiveWorkspaceStateInput();});
    });
    QObject::connect(saveLiveAsNewAct,&QAction::triggered,q,[this]{
        QString why;
        auto created=projectUi::showNewProjectWizard(q,&why,[this]{return buildLiveWorkspaceStateInput();},2);
        if(created)switchToProject(created->id);
        else if(!why.isEmpty())showError(why);
    });
    QObject::connect(saveSnapAct,&QAction::triggered,q,[this]{
        QString err;
        ConnectionConfig cfg;
        if(profileIndex>=0&&profileIndex<profiles.size()&&readConfig(&cfg,&err))profiles[profileIndex]=cfg;
        if(!corruptedAssets.contains(QStringLiteral("profiles.json"))&&!saveProfiles(profiles,&err)){showError(err);return;}
        if(!corruptedAssets.contains(QStringLiteral("commands.json"))&&!saveCommands(commands,&err)){showError(err);return;}
        if(!corruptedAssets.contains(QStringLiteral("autoreply.json"))&&!saveAutoReplyRules(autoReplyRules,&err)){showError(err);return;}
        if(!corruptedAssets.contains(QStringLiteral("parser-rules.json"))&&!saveProtocolParserRules(parserRules,&err)){showError(err);return;}
        if(workflowPage&&!workflowPage->currentWorkflowFilePath().isEmpty()&&workflowPage->isDirty()){
            QString wfErr;if(!workflowPage->saveFile(workflowPage->currentWorkflowFilePath(),&wfErr)){showError(wfErr);return;}
        }
        if(saveProjectWorkbenchState(captureWorkbenchSnapshot(),{},&err)){
            q->statusBar()->showMessage(QStringLiteral("已保存工程「%1」的完整工作台现场（连接方案、多会话标签、收发编码、CRC、解析规则与指令）。").arg(activeWorkspaceProject().name),5000);
        }else{
            showError(err);
        }
    });
    QObject::connect(editMetaAct,&QAction::triggered,q,[this]{
        auto proj=activeWorkspaceProject();
        if(projectUi::showEditProjectMetaDialog(q,&proj)){
            refreshProjectSelector();
            if(workflowPage)workflowPage->refreshProjectContext(false);
            q->statusBar()->showMessage(QStringLiteral("已更新工程「%1」信息与公共环境变量。").arg(proj.name),4000);
        }
    });
    QObject::connect(cloneProjAct,&QAction::triggered,q,[this]{
        const auto cur=activeWorkspaceProject();
        bool ok=false;
        const QString newName=QInputDialog::getText(q,QStringLiteral("克隆当前联调工程"),QStringLiteral("新工程名称："),QLineEdit::Normal,cur.name+QStringLiteral(" 副本"),&ok);
        if(!ok||newName.trimmed().isEmpty())return;
        saveProjectWorkbenchState(captureWorkbenchSnapshot());
        QString err;WorkspaceProjectInfo cloned;
        if(!cloneWorkspaceProject(cur.id,newName.trimmed(),&cloned,&err)){showError(err);return;}
        switchToProject(cloned.id);
    });
    QObject::connect(exportProjAct,&QAction::triggered,q,[this]{
        const auto cur=activeWorkspaceProject();
        ConnectionConfig cfg;QString err;
        if(profileIndex>=0&&profileIndex<profiles.size()&&readConfig(&cfg,&err))profiles[profileIndex]=cfg;
        if(!corruptedAssets.contains(QStringLiteral("profiles.json"))&&!saveProfiles(profiles,&err)){showError(err);return;}
        if(!corruptedAssets.contains(QStringLiteral("commands.json"))&&!saveCommands(commands,&err)){showError(err);return;}
        if(!corruptedAssets.contains(QStringLiteral("autoreply.json"))&&!saveAutoReplyRules(autoReplyRules,&err)){showError(err);return;}
        if(!corruptedAssets.contains(QStringLiteral("parser-rules.json"))&&!saveProtocolParserRules(parserRules,&err)){showError(err);return;}
        if(!saveProjectWorkbenchState(captureWorkbenchSnapshot(),{},&err)){showError(err);return;}
        const QString out=QFileDialog::getSaveFileName(q,QStringLiteral("导出联调工程包"),cur.name+QStringLiteral(".pbproj.json"),QStringLiteral("PortBridge 联调工程包 (*.pbproj.json)"));
        if(out.isEmpty())return;
        if(exportWorkspaceProjectBundle(cur.id,out,&err))
            q->statusBar()->showMessage(QStringLiteral("已导出工程包：%1").arg(QFileInfo(out).fileName()),5000);
        else
            showError(err);
    });
    QObject::connect(importProjAct,&QAction::triggered,q,[this]{
        const QString in=QFileDialog::getOpenFileName(q,QStringLiteral("导入联调工程包"),{},QStringLiteral("PortBridge 联调工程包 (*.pbproj.json);;JSON (*.json)"));
        if(in.isEmpty())return;
        QString err;WorkspaceProjectInfo imported;
        if(!importWorkspaceProjectBundle(in,&imported,&err)){showError(err);return;}
        switchToProject(imported.id);
    });
    QObject::connect(deleteProjectAction,&QAction::triggered,q,[this]{
        const auto cur=activeWorkspaceProject();
        if(cur.id==QStringLiteral("default")){showError(QStringLiteral("默认工作区不能删除。"));return;}
        QMessageBox confirm(q);confirm.setObjectName("deleteProjectConfirmation");
        confirm.setWindowTitle(QStringLiteral("删除联调工程"));
        confirm.setText(QStringLiteral("确定删除工程「%1」及其专属连接方案、指令与工程流程吗？此操作不可撤销。").arg(cur.name));
        auto* delBtn=confirm.addButton(QStringLiteral("确认删除"),QMessageBox::DestructiveRole);
        auto* keepBtn=confirm.addButton(QStringLiteral("取消"),QMessageBox::RejectRole);
        confirm.setDefaultButton(keepBtn);confirm.exec();
        if(confirm.clickedButton()!=delBtn)return;
        const QString toDelete=cur.id;
        if(!switchToProject(QStringLiteral("default"),false))return;
        QString err;
        if(!deleteWorkspaceProject(toDelete,&err))showError(err);
        refreshProjectSelector();
        if(workflowPage)workflowPage->refreshProjectContext(false);
    });
    QObject::connect(workflowPage->runner(),&WorkflowRunner::stateChanged,q,[this]{updateState();});
    QObject::connect(workflowPage->runner(),&WorkflowRunner::resourceChanged,q,[this]{synchronizeWorkflowResource();updateState();});
    shell->addWidget(pages);shell->setChildrenCollapsible(false);
    shell->setStretchFactor(0,0);shell->setStretchFactor(1,1);shell->setSizes({232,1154});bodyLayout->addWidget(shell,1);outer->addWidget(body,1);q->setCentralWidget(central);
    QObject::connect(themeButton,&QPushButton::clicked,q,[this]{dark=!dark;applyTheme();});navigate(0);
    footer=label({},"statusSummary");q->statusBar()->setFixedHeight(28);q->statusBar()->setSizeGripEnabled(false);q->statusBar()->addWidget(footer,1);
    auto* operations=q->menuBar()->addMenu(QStringLiteral("操作(&O)"));menu->setMenu(operations);q->menuBar()->hide();
    auto action=[this,operations](const QString& text,const QKeySequence& shortcut,auto fn){auto* a=new QAction(text,q);a->setShortcut(shortcut);q->addAction(a);operations->addAction(a);QObject::connect(a,&QAction::triggered,q,fn);};
    action(QStringLiteral("搜索样本 / 搜索HTTP目录 / 聚焦WebSocket URL"),QKeySequence("Ctrl+K"),[this]{navigate(0);if(workspaceMode==1)httpPage->focusRequestSearch();else if(workspaceMode==2)webSocketPage->focusUrl();else{filter->setFocus();filter->selectAll();}});
    action(QStringLiteral("发送当前内容 / 取消HTTP / 停止周期"),QKeySequence("Ctrl+Return"),[this]{if(workspaceMode>0){if(pages->currentIndex()==0&&(workspaceMode==1||workspaceMode==2))(workspaceMode==1?httpPage:webSocketPage)->triggerShortcutSend();}else send();});
    action(QStringLiteral("开始 / 停止记录"),QKeySequence("Ctrl+Shift+R"),[this]{toggleRecording();});
    action(QStringLiteral("停止周期 / 取消连接或请求"),QKeySequence(Qt::Key_Escape),[this]{if(pages->currentIndex()==0&&(workspaceMode==1||workspaceMode==2)){auto* session=(workspaceMode==1?httpPage:webSocketPage)->session();if(session->active()&&!session->connected())session->cancel();}else if(c->periodicActive())c->stopPeriodic();else if(c->connecting())c->stop();updateState();});
    auto* copyAction=new QAction(QStringLiteral("复制选中原始 HEX"),table);copyAction->setShortcut(QKeySequence::Copy);copyAction->setShortcutContext(Qt::WidgetShortcut);table->addAction(copyAction);operations->addAction(copyAction);
    QObject::connect(copyAction,&QAction::triggered,q,[this]{if(table->selectionModel()->hasSelection()){const auto* r=model->record(proxy->mapToSource(table->currentIndex()).row());if(r)QApplication::clipboard()->setText(hexBytes(recordBytes(*r)));}});
    operations->addSeparator();
    auto* mcpAction=operations->addAction(QStringLiteral("本地 AI / MCP 桥接…"));
    mcpAction->setObjectName(QStringLiteral("localMcpBridgeAction"));
    QObject::connect(mcpAction,&QAction::triggered,q,[this]{openLocalMcpBridgeDialog();});
}
void MainWindow::Impl::navigate(int index) {
    if(!pages) return;
    if(index==1) refreshCaptures(true);
    auto* side=q->findChild<QWidget*>("connectionSidebar");
    const bool hideSide=index==3||(index==0&&workspaceMode!=0);
    if(hideSide&&!side->isHidden()){communicationShellState=shell->saveState();side->hide();}
    else if(!hideSide&&side->isHidden()){side->show();if(!communicationShellState.isEmpty())shell->restoreState(communicationShellState);}
    q->setMinimumSize(hideSide?QSize(1024,768):QSize(1100,760));
    pages->setCurrentIndex(index);
    if(index==0&&workspaceMode==0)scheduleWorkspaceReflow();
    for(int i=0;i<4;++i){navigation[i]->setChecked(i==index);railNavigation[i]->setChecked(i==index);railNavigation[i]->setIcon(design::icon(i==0?design::Icon::Workspace:i==1?design::Icon::Folder:i==2?design::Icon::Terminal:design::Icon::Workflow,QColor(i==index?design::soft::colors(dark).accent:design::soft::colors(dark).muted),20));}
}

bool MainWindow::Impl::prepareManualProtocol(ProtocolDebugSession* target,QString* error) {
    if(error)error->clear();
    const bool forWorkflow = (target == nullptr);
    const bool flowActive = workflowOwnsUi();
    auto* http = httpPage ? httpPage->session() : nullptr;
    auto* ws = webSocketPage ? webSocketPage->session() : nullptr;
    auto* api = httpPage ? httpPage->backendApiSession() : nullptr;
    auto* authentication = httpPage ? httpPage->authenticationSession() : nullptr;
    const bool targetIsHttpFamily = (target == http || target == api || target == authentication);
    const bool targetIsWs = (target == ws && ws != nullptr);
    const bool checkHttpFamily = forWorkflow || targetIsHttpFamily;
    const bool checkWs = forWorkflow || targetIsWs;
    const bool authenticationActive = checkHttpFamily && authentication && authentication != target && authentication->active();
    const auto authenticationEpoch = authentication ? authentication->epoch() : 0;
    const bool apiActive = checkHttpFamily && api && api != target && api->active();
    const auto apiEpoch = api ? api->epoch() : 0;
    const bool httpActive = checkHttpFamily && http && http != target && http->active();
    const bool wsActive = checkWs && ws && ws != target && ws->active();
    if(!flowActive && !httpActive && !wsActive && !apiActive && !authenticationActive) return true;
    const auto httpEpoch = http ? http->epoch() : 0, wsEpoch = ws ? ws->epoch() : 0;
    const auto httpPhase = http ? http->phase() : ProtocolDebugSession::Phase::Idle;
    const auto wsPhase = ws ? ws->phase() : ProtocolDebugSession::Phase::Idle;
    const auto flowId = workflowPage ? workflowPage->runner()->runId() : QString();
    QMessageBox confirm(q);confirm.setObjectName("manualProtocolResourceConfirmation");confirm.setWindowTitle(QStringLiteral("切换活动通信"));
    confirm.setText(QStringLiteral("发起新的操作前，需要结束冲突的同域或工作流活动。串口/TCP/UDP、HTTP 与 WebSocket 可独立并发运行。"));
    QStringList activities;if(flowActive)activities<<QStringLiteral("正在运行的工作流");if(httpActive)activities<<QStringLiteral("正在等待响应的HTTP请求");if(wsActive)activities<<QStringLiteral("WebSocket连接或握手");if(apiActive)activities<<QStringLiteral("正在获取后端接口定义");if(authenticationActive)activities<<QStringLiteral("正在进行OAuth/OIDC认证");
    confirm.setInformativeText(activities.join('\n'));
    auto* proceed=confirm.addButton(QStringLiteral("结束冲突活动并继续"),QMessageBox::AcceptRole);auto* keep=confirm.addButton(QStringLiteral("保留当前活动"),QMessageBox::RejectRole);confirm.setDefaultButton(keep);confirm.exec();
    if(confirm.clickedButton()!=proceed){if(error)*error=QStringLiteral("已保留当前活动，新的通信未开始。");return false;}
    if((checkHttpFamily && authentication && authentication->epoch()!=authenticationEpoch) ||
       (checkHttpFamily && api && api->epoch()!=apiEpoch) ||
       (checkHttpFamily && http && (http->epoch()!=httpEpoch || http->phase()!=httpPhase)) ||
       (checkWs && ws && (ws->epoch()!=wsEpoch || ws->phase()!=wsPhase)) ||
       workflowOwnsUi()!=flowActive ||
       (workflowPage && workflowPage->runner()->runId()!=flowId)){
        if(error)*error=QStringLiteral("确认期间活动状态已变更；保留现状，请重新操作。");
        return false;
    }
    if(target){const auto contextError=target->pendingContextError();if(!contextError.isEmpty()){if(error)*error=contextError;return false;}}
    if(flowActive)workflowPage->runner()->stop();
    if(httpActive)http->cancel();
    if(apiActive)api->cancel();
    if(authenticationActive)authentication->cancel();
    if(wsActive)ws->cancel();
    updateState();return true;
}

bool MainWindow::Impl::prepareWorkflowRun(const WorkflowDocument& document,QString* error) {
    if(error)error->clear();
    if(workflowOwnsUi()){if(error)*error=QStringLiteral("已有工作流正在执行。");return false;}
    const auto issues=document.validate();
    if(!issues.isEmpty()){if(error)*error=issues.front().message;return false;}
    bool borrowedDefault=false;std::optional<ConnectionConfig> ownedDefaultConfig;
    QVector<ConnectionConfig> ownedSnapshots;
    QVector<SessionController*> borrowedControllers;
    auto resolveHandleController=[&](const QString& handle)->SessionController*{
        if(handle.isEmpty()||handle==QStringLiteral("default"))return activityController();
        if(handle.startsWith(QStringLiteral("tab"),Qt::CaseInsensitive)){
            bool ok=false;const int num=handle.mid(3).toInt(&ok);
            if(ok&&num>=1&&num<=int(sessionTabs.size())){
                const int idx=num-1;
                if(idx==currentSessionTab)return parkedController?parkedController:c;
                auto& tab=sessionTabs[std::size_t(idx)];
                return tab.parkedController?tab.parkedController:tab.c;
            }
        }
        for(const auto& item:collectActiveSessions())
            if(item.second&&QString::fromStdString(item.second->config().name)==handle)return item.second;
        return activityController();
    };
    for(const auto& node:document.nodes){
        if(node.type!=QStringLiteral("raw"))continue;
        const QString handle=node.parameters.value("handle").toString().trimmed();
        const bool isDefault=(handle.isEmpty()||handle==QStringLiteral("default"));
        const auto ownership=node.parameters.value("ownership").toString(QStringLiteral("borrow"));
        if(ownership==QStringLiteral("owned")||ownership==QStringLiteral("流程建立并释放")){
            ConnectionConfig config;QString why;
            if(!workflowConnectionConfigFromJson(node.parameters.value("config").toObject(),&config,&why)){if(error)*error=why;return false;}
            if(isDefault){
                if(!ownedDefaultConfig)ownedDefaultConfig=config;
                ownedSnapshots.push_back(config);
            }
        }else{
            if(isDefault)borrowedDefault=true;
            auto* target=resolveHandleController(handle);
            if(!target||!target->connected()){if(error)*error=QStringLiteral("此流程需要借用已连接的调试会话，请先在工作台建立连接。");return false;}
            if(!borrowedControllers.contains(target))borrowedControllers.push_back(target);
            if(node.parameters.value("config").isObject()){
                ConnectionConfig expected;QString why;
                if(!workflowConnectionConfigFromJson(node.parameters.value("config").toObject(),&expected,&why)||workflowConnectionConfigToJson(expected)!=workflowConnectionConfigToJson(target->config())){
                    if(error)*error=QStringLiteral("借用的活动会话与工作流配置快照不一致，原任务已保留。");
                    return false;
                }
            }
        }
    }
    auto* active=activityController();
    if(borrowedDefault&&ownedDefaultConfig){if(error)*error=QStringLiteral("默认句柄不能同时借用连接又替换为流程拥有的连接；请为第二连接指定独立资源句柄（handle）。");return false;}
    if(!prepareManualProtocol(nullptr,error))return false;
    const auto activityEpoch=active->sessionEpoch();
    const auto activitySnapshot=workflowConnectionConfigToJson(active->config());
    const bool occupied=active->connected()||active->connecting();
    const bool replace=occupied&&ownedDefaultConfig.has_value();
    bool stopPeriodic=false;
    for(auto* bc:borrowedControllers)if(bc&&bc->periodicActive())stopPeriodic=true;
    if(replace||stopPeriodic){
        QMessageBox confirm(q);confirm.setObjectName("workflowResourceConfirmation");confirm.setWindowTitle(QStringLiteral("工作流资源计划"));
        confirm.setIcon(QMessageBox::Information);
        confirm.setText(replace?QStringLiteral("运行此流程将停止当前默认会话的连接、周期发送和记录，再建立流程拥有的默认连接。"):
                              QStringLiteral("流程将借用当前连接，需要先停止周期发送。已有连接和记录会保留。"));
        confirm.setInformativeText(QStringLiteral("当前方案：%1\n周期发送：%2 · 原始记录：%3")
            .arg(fromStd(active->config().name),active->periodicActive()?QStringLiteral("运行中"):QStringLiteral("未开启"),active->recording()?QStringLiteral("记录中"):QStringLiteral("未开启")));
        auto* proceed=confirm.addButton(replace?QStringLiteral("停止旧任务并运行"):QStringLiteral("停止周期并运行"),QMessageBox::AcceptRole);
        auto* cancel=confirm.addButton(QStringLiteral("保留当前任务"),QMessageBox::RejectRole);confirm.setDefaultButton(cancel);confirm.exec();
        if(confirm.clickedButton()!=proceed){if(error)*error=QStringLiteral("已保留当前任务，流程未启动。");return false;}
        if(active!=activityController()||active->sessionEpoch()!=activityEpoch||workflowConnectionConfigToJson(active->config())!=activitySnapshot){if(error)*error=QStringLiteral("确认期间活动会话已变更，原任务已保留；请重新运行并确认。");return false;}
        for(auto* bc:borrowedControllers)if(bc)bc->stopPeriodic();
        if(replace){active->stopPeriodic();active->stopRecording();active->stop();}
    }
    if(ownedDefaultConfig){
        const auto snapshot=workflowConnectionConfigToJson(*ownedDefaultConfig);int index=-1;
        for(int i=0;i<profiles.size();++i)if(workflowConnectionConfigToJson(profiles[i])==snapshot){index=i;break;}
        if(index<0){profiles.push_back(*ownedDefaultConfig);index=profiles.size()-1;}
        activateProfile(index);
    }
    workflowOwnedConfigs=std::move(ownedSnapshots);
    updateState();return true;
}

void MainWindow::Impl::synchronizeWorkflowResource() {
    if(!workflowOwnsUi()||workflowOwnedConfigs.isEmpty())return;
    auto* active=activityController();
    if(!workflowPage->runner()->usesSession(active)||(!active->connected()&&!active->connecting()))return;
    const auto actual=active->config();const auto snapshot=workflowConnectionConfigToJson(actual);
    const bool owned=std::any_of(workflowOwnedConfigs.begin(),workflowOwnedConfigs.end(),[&](const ConnectionConfig& config){return workflowConnectionConfigToJson(config)==snapshot;});
    if(!owned)return;
    const int activityIndex=parkedController?parkedProfile:profileIndex;
    if(activityIndex>=0&&activityIndex<profiles.size()&&workflowConnectionConfigToJson(profiles[activityIndex])==snapshot)return;
    int index=-1;for(int i=0;i<profiles.size();++i)if(workflowConnectionConfigToJson(profiles[i])==snapshot){index=i;break;}
    if(index<0){profiles.push_back(actual);index=profiles.size()-1;}
    active->clearDisplay();
    // Owned resource transitions occur on the captured controller. Keep the
    // parked model with that controller, but retire the previous resource's text.
    if(parkedController){
        parkedProfile=index;parkedModel->clear();parkedDocument->clear();parkedOrdinal=0;parkedOmitted=0;parkedError.clear();
        refreshProfiles();
    }else{
        profileIndex=index;model->clear();streamView->clear();lastDisplaySequence=0;streamOmittedCharacters=0;trend->clear();
        refreshProfiles();applyConfig(actual);settings.setValue("ui/profile",index);
    }
}

QWidget* MainWindow::Impl::buildSidebar() {
    auto* side=new QWidget;side->setObjectName("connectionSidebar");side->setMinimumWidth(210);side->setMaximumWidth(390);
    auto* l=new QVBoxLayout(side);l->setContentsMargins(14,15,14,14);l->setSpacing(10);
    auto* heading=rowLayout();auto* section=label(QStringLiteral("当前方案"));section->setProperty("sectionHeading",true);heading->addWidget(section);profileCount=label({},"profileCount");profileCount->setProperty("muted",true);heading->addWidget(profileCount);heading->addStretch();
    auto* add=button(QStringLiteral("新建连接方案"),"addProfile");add->setProperty("iconOnly",true);add->setFixedSize(24,24);heading->addWidget(add);l->addLayout(heading);
    profilePicker=named(new design::ProfilePicker(side),"profilePicker");l->addWidget(profilePicker);
    profilesPopup=named(new QMenu(side),"profilesPopup");profilePicker->setMenu(profilesPopup);
    auto* choices=new QWidget;choices->setMinimumWidth(340);auto* choiceLayout=new QVBoxLayout(choices);choiceLayout->setContentsMargins(12,10,12,10);choiceLayout->setSpacing(8);
    auto* choiceHeading=label(QStringLiteral("切换连接方案"));choiceHeading->setProperty("sectionHeading",true);choiceLayout->addWidget(choiceHeading);
    profileSearch=named(new QLineEdit,"profileSearch");profileSearch->setPlaceholderText(QStringLiteral("搜索名称、协议或地址"));profileSearch->setClearButtonEnabled(true);profileSearch->setAccessibleName(QStringLiteral("搜索保存的连接方案"));choiceLayout->addWidget(profileSearch);
    profileList=named(new design::ProfileList,"profileList");profileList->setAccessibleName(QStringLiteral("保存的连接方案"));profileList->setItemDelegate(new design::ProfileDelegate(profileList));profileList->setMouseTracking(true);profileList->setSpacing(0);choiceLayout->addWidget(profileList);
    noProfileMatches=label(QStringLiteral("没有匹配方案，试试其他名称或地址。"),"noProfileMatches");noProfileMatches->setWordWrap(true);noProfileMatches->hide();choiceLayout->addWidget(noProfileMatches);
    auto* choiceNote=label(QStringLiteral("选择仅切换查看；启动另一方案才替换当前通信。"));choiceNote->setProperty("small",true);choiceNote->setWordWrap(true);choiceLayout->addWidget(choiceNote);
    auto* chooseAction=new QWidgetAction(profilesPopup);chooseAction->setDefaultWidget(choices);profilesPopup->addAction(chooseAction);
    returnActiveProfile=button({},"returnActiveProfile");returnActiveProfile->setProperty("textAction",true);returnActiveProfile->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);returnActiveProfile->hide();l->addWidget(returnActiveProfile);
    QObject::connect(returnActiveProfile,&QPushButton::clicked,q,[this]{if(parkedController){profilesPopup->close();selectProfile(parkedProfile);}});
    QObject::connect(profileSearch,&QLineEdit::textChanged,q,[this]{filterProfiles();});
    QObject::connect(profileSearch,&QLineEdit::returnPressed,q,[this]{if(auto* selected=profileList->currentItem();selected&&!selected->isHidden()){profilesPopup->close();return;}for(int i=0;i<profileList->count();++i)if(!profileList->item(i)->isHidden()){profileList->setCurrentRow(i);profilesPopup->close();return;}});
    QObject::connect(profilesPopup,&QMenu::aboutToShow,q,[this]{profileSearch->clear();filterProfiles();profileList->scrollToItem(profileList->currentItem());QTimer::singleShot(0,profileSearch,[this]{profileSearch->setFocus();});});
    QObject::connect(profileList,&QAbstractItemView::clicked,profilesPopup,&QMenu::close);QObject::connect(profileList,&QAbstractItemView::activated,profilesPopup,&QMenu::close);
    auto* edit=button(QStringLiteral("编辑"),"editProfile");auto* remove=button(QStringLiteral("删除"),"removeProfile");auto* save=button(QStringLiteral("保存"),"saveProfiles");auto* imp=button(QStringLiteral("导入"),"importProfiles");auto* exp=button(QStringLiteral("导出"),"exportProfiles");
    auto* more=named(new QToolButton,"profileMoreMenu");more->setText(QStringLiteral("⋯"));more->setAccessibleName(QStringLiteral("连接方案更多操作"));more->setToolTip(more->accessibleName());more->setProperty("iconOnly",true);more->setFixedSize(24,24);more->setPopupMode(QToolButton::InstantPopup);heading->addWidget(more);
    auto* profileMenu=new QMenu(side);more->setMenu(profileMenu);
    for(auto* b:{edit,remove,save,imp,exp}){b->setParent(side);b->hide();auto* a=profileMenu->addAction(b->text());QObject::connect(a,&QAction::triggered,b,&QPushButton::click);}
    profileList->setContextMenuPolicy(Qt::CustomContextMenu);QObject::connect(profileList,&QWidget::customContextMenuRequested,q,[profileMenu,this](const QPoint& point){profileMenu->exec(profileList->mapToGlobal(point));});
    auto* divider=named(new QFrame,"sidebarDivider");divider->setFixedHeight(1);l->addWidget(divider);
    auto* configHeader=rowLayout();auto* configHeading=label(QStringLiteral("连接配置"),"connectionConfigHeading");configHeading->setProperty("sectionHeading",true);configHeader->addWidget(configHeading,1);transportTag=label({},"connectionTransportTag");transportTag->setProperty("small",true);transportTag->setFont(design::font(9,true));configHeader->addWidget(transportTag);l->addLayout(configHeader);
    connectionFields=named(new QWidget,"connectionFields"); auto* fields=new QVBoxLayout(connectionFields);connectionLayout=fields;fields->setContentsMargins(0,0,0,0);fields->setSpacing(10);
    serialFields=new QWidget; auto* sf=new QFormLayout(serialFields);sf->setContentsMargins(0,0,0,0);
    serialPort=combo({},"serialPort");serialPort->setEditable(true);serialPort->setItemDelegate(new SerialPortItemDelegate(serialPort));serialPort->view()->setMinimumWidth(260);serialPort->lineEdit()->setPlaceholderText(QStringLiteral("选择或输入串口"));serialPort->setToolTip(QStringLiteral("真实串口枚举；无设备时可手动输入端口名称。"));
    auto* serialRow=rowLayout();serialRow->addWidget(serialPort,1);auto* refresh=button(QStringLiteral("刷新"),"refreshPorts");serialRow->addWidget(refresh);buddy(sf,QStringLiteral("串口设备"),panel(serialRow));
    baud=combo({"9600","19200","38400","57600","115200","230400","460800","921600","1000000","2000000"},"baudRate");baud->setEditable(true);baud->setCurrentText("115200");buddy(sf,QStringLiteral("波特率"),baud);
    dataBits=combo({"5","6","7","8"},"dataBits");dataBits->setCurrentText("8");
    parity=combo({"None","Even","Odd","Space","Mark"},"parity");
    stopBits=combo({"1","1.5","2"},"stopBits");flow=combo({"None","Hardware","Software"},"flowControl");
    auto pair=[&](const QString& a,QWidget* first,const QString& b,QWidget* second){auto* r=rowLayout();for(const auto& entry:{qMakePair(a,first),qMakePair(b,second)}){auto* column=new QVBoxLayout;column->setSpacing(4);auto* caption=label(entry.first);caption->setBuddy(entry.second);caption->setProperty("fieldCaption",true);entry.second->setAccessibleName(entry.first);column->addWidget(caption);column->addWidget(entry.second);r->addLayout(column,1);}sf->addRow(panel(r));};
    pair(QStringLiteral("数据位"),dataBits,QStringLiteral("校验"),parity);pair(QStringLiteral("停止位"),stopBits,QStringLiteral("流控"),flow);
    auto* linesRow=rowLayout();dtrCheck=named(new QCheckBox("DTR"),"serialDtr");dtrCheck->setToolTip(QStringLiteral("控制串口 DTR 引脚电平；可在连接中实时切换"));rtsCheck=named(new QCheckBox("RTS"),"serialRts");rtsCheck->setToolTip(QStringLiteral("控制串口 RTS 引脚电平（硬件流控关闭时有效）"));modemStatus=label(QStringLiteral("CTS - · DSR -"),"serialModemStatus");modemStatus->setProperty("small",true);modemStatus->setProperty("muted",true);linesRow->addWidget(dtrCheck);linesRow->addWidget(rtsCheck);linesRow->addStretch();linesRow->addWidget(modemStatus);
    auto* serialPins=named(panel(linesRow),"serialPinsPanel");
    QObject::connect(dtrCheck,&QCheckBox::toggled,q,[this]{if(!loading){c->setSerialLines(dtrCheck->isChecked(),rtsCheck->isChecked());if(profileIndex>=0&&profileIndex<profiles.size()){profiles[profileIndex].dtr=dtrCheck->isChecked();profiles[profileIndex].rts=rtsCheck->isChecked();}}});
    QObject::connect(rtsCheck,&QCheckBox::toggled,q,[this]{if(!loading){c->setSerialLines(dtrCheck->isChecked(),rtsCheck->isChecked());if(profileIndex>=0&&profileIndex<profiles.size()){profiles[profileIndex].dtr=dtrCheck->isChecked();profiles[profileIndex].rts=rtsCheck->isChecked();}}});
    fields->addWidget(serialFields);
    fields->addWidget(serialPins);
    localFields=new QWidget;auto* lf=new QFormLayout(localFields);localForm=lf;lf->setContentsMargins(0,0,0,0);
    localAddress=combo({},"localAddress");localAddress->setEditable(true);buddy(lf,QStringLiteral("本地 IPv4"),localAddress);
    localPort=spin(0,65535,9000,"localPort");localPort->setSpecialValueText(QStringLiteral("系统分配"));localPortCaption=label(QStringLiteral("本地端口"));localPortCaption->setBuddy(localPort);localPort->setAccessibleName(localPortCaption->text());lf->addRow(localPortCaption,localPort);
    udpBroadcastCheck=named(new QCheckBox(QStringLiteral("允许 UDP 广播")),"udpBroadcastEnabled");udpBroadcastCheck->setToolTip(QStringLiteral("启用 SO_BROADCAST，允许向 255.255.255.255 或子网广播地址发送数据报"));lf->addRow(udpBroadcastCheck);
    multicastGroupEdit=named(new QLineEdit,"multicastGroupEdit");multicastGroupEdit->setPlaceholderText(QStringLiteral("例如 239.255.0.1（可选）"));multicastGroupEdit->setClearButtonEnabled(true);buddy(lf,QStringLiteral("UDP 组播组"),multicastGroupEdit);
    fields->addWidget(localFields);
    tcpOptionsWidget=named(new QWidget,"tcpOptionsWidget");tcpOptionsForm=new QFormLayout(tcpOptionsWidget);tcpOptionsForm->setContentsMargins(0,0,0,0);tcpOptionsForm->setRowWrapPolicy(QFormLayout::WrapAllRows);tcpOptionsForm->setVerticalSpacing(6);
    tcpKeepAliveCheck=named(new QCheckBox(QStringLiteral("TCP KeepAlive 保活")),"tcpKeepAliveEnabled");tcpOptionsForm->addRow(tcpKeepAliveCheck);
    autoReconnectCheck=named(new QCheckBox(QStringLiteral("断线自动重连")),"autoReconnectEnabled");tcpOptionsForm->addRow(autoReconnectCheck);
    reconnectIntervalSpin=spin(200,60000,3000,"reconnectIntervalMs");reconnectIntervalSpin->setSuffix(" ms");buddy(tcpOptionsForm,QStringLiteral("重连间隔"),reconnectIntervalSpin);
    QObject::connect(autoReconnectCheck,&QCheckBox::toggled,q,[this](bool on){tcpOptionsForm->setRowVisible(reconnectIntervalSpin,on&&profiles[profileIndex].kind==TransportKind::TcpClient);});
    fields->addWidget(tcpOptionsWidget);
    framingWidget=named(new QWidget,"framingWidget");auto* ff=new QFormLayout(framingWidget);ff->setContentsMargins(0,0,0,0);ff->setRowWrapPolicy(QFormLayout::WrapAllRows);ff->setVerticalSpacing(6);
    framingMode=combo({QStringLiteral("无分帧（原始读取块）"),QStringLiteral("超时合包（串口推荐）"),QStringLiteral("分隔符断帧（HEX帧尾）")},"framingMode");
    framingMode->setItemData(0,QStringLiteral("none"));framingMode->setItemData(1,QStringLiteral("timeout"));framingMode->setItemData(2,QStringLiteral("delimiter"));
    buddy(ff,QStringLiteral("接收分帧"),framingMode);
    framingTimeout=spin(5,5000,20,"framingTimeoutMs");framingTimeout->setSuffix(" ms");buddy(ff,QStringLiteral("空闲超时"),framingTimeout);
    framingDelimiter=named(new QLineEdit("0D 0A"),"framingDelimiter");framingDelimiter->setPlaceholderText(QStringLiteral("例如 0D 0A 或 7E"));buddy(ff,QStringLiteral("帧尾 HEX"),framingDelimiter);
    auto updateFramingVisibility=[ff,this]{const int idx=framingMode->currentIndex();ff->setRowVisible(framingTimeout,idx==1);ff->setRowVisible(framingDelimiter,idx==2);};
    QObject::connect(framingMode,&QComboBox::currentIndexChanged,q,updateFramingVisibility);updateFramingVisibility();
    fields->addWidget(framingWidget);
    remoteFields=new QWidget;remoteLayout=new QGridLayout(remoteFields);remoteLayout->setContentsMargins(0,0,0,0);remoteLayout->setHorizontalSpacing(7);remoteLayout->setVerticalSpacing(5);
    remoteAddress=named(new QLineEdit("127.0.0.1"),"remoteAddress");remoteAddressCaption=label(QStringLiteral("目标 IP / 域名"));remoteAddressCaption->setBuddy(remoteAddress);remoteAddress->setAccessibleName(remoteAddressCaption->text());
    remotePort=spin(0,65535,9001,"remotePort");remotePortCaption=label(QStringLiteral("目标端口"));remotePortCaption->setBuddy(remotePort);remotePort->setAccessibleName(remotePortCaption->text());fields->addWidget(remoteFields);
    connectionError=label({},"connectionError");connectionError->setWordWrap(true);connectionError->setProperty("error",true);fields->addWidget(connectionError);
    connectButton=button(QStringLiteral("绑定端口"),"connectButton");connectButton->setProperty("primary",true);fields->addWidget(connectButton);
    auto* advanced=named(new QToolButton,"advancedSettings");advanced->setText(QStringLiteral("高级参数"));advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);advanced->setCheckable(true);fields->addWidget(advanced);
    auto* advancedWidget=named(new QWidget,"advancedFields");advancedFields=advancedWidget;auto* af=new QFormLayout(advancedWidget);advancedForm=af;af->setContentsMargins(0,0,0,0);
    timeout=spin(1,600000,5000,"connectTimeout");timeout->setSuffix(" ms");buddy(af,QStringLiteral("连接超时"),timeout);
    // Keep historical objectNames for integrations; these editors expose exact
    // bytes, including non-MiB-aligned imported values across the schema range.
    rxBuffer=spin(1,1073741824,64*1024*1024,"receiveBufferMiB");rxBuffer->setSuffix(" B");buddy(af,QStringLiteral("请求接收缓冲（字节）"),rxBuffer);
    txBuffer=spin(1,1073741824,8*1024*1024,"sendBufferMiB");txBuffer->setSuffix(" B");buddy(af,QStringLiteral("请求发送缓冲（字节）"),txBuffer);
    sendQueue=spin(1,1073741824,8*1024*1024,"sendQueueMiB");sendQueue->setSuffix(" B");buddy(af,QStringLiteral("待发送上限（字节）"),sendQueue);
    sequence=named(new QCheckBox(QStringLiteral("测试序号分析（默认关闭）")),"sequenceEnabled");af->addRow(sequence);
    seqOffset=spin(0,67108856,0,"sequenceOffset");buddy(af,QStringLiteral("uint64 字节偏移"),seqOffset);
    seqBigEndian=named(new QCheckBox(QStringLiteral("大端序")),"sequenceBigEndian");seqBigEndian->setChecked(true);af->addRow(seqBigEndian);
    seqWindow=spin(1,1048576,1024,"sequenceWindow");buddy(af,QStringLiteral("有限观察窗口"),seqWindow);
    auto* seqNote=label(QStringLiteral("仅分析 UDP 数据报内指定位置的 uint64 序号；内部记录 # 不是远端序号。"),"sequenceHelp");seqNote->setWordWrap(true);af->addRow(seqNote);
    advancedWidget->hide();fields->addWidget(advancedWidget);fields->addStretch(1);
    for(auto* form:{sf,lf,af}){form->setRowWrapPolicy(QFormLayout::WrapAllRows);form->setVerticalSpacing(7);}
    QObject::connect(advanced,&QToolButton::toggled,advancedWidget,&QWidget::setVisible);QObject::connect(advanced,&QToolButton::toggled,q,[this,advanced](bool expanded){advanced->setIcon(design::icon(expanded?design::Icon::Down:design::Icon::Right,design::soft::colors(dark).muted,12));});
    l->addWidget(scrollPanel(connectionFields),1);
    auto* interfaceRow=rowLayout();auto* interfaceIcon=named(new QLabel,"interfaceIcon");interfaceIcon->setFixedSize(16,16);interfaceRow->addWidget(interfaceIcon);interfaceInfo=label({},"interfaceInfo");interfaceInfo->setProperty("muted",true);interfaceInfo->setProperty("small",true);interfaceRow->addWidget(interfaceInfo,1);l->addLayout(interfaceRow);
    QObject::connect(profileList,&QListWidget::currentRowChanged,q,[this](int i){if(!loading)selectProfile(i);});
    QObject::connect(add,&QPushButton::clicked,q,[this]{editProfile(true);});QObject::connect(edit,&QPushButton::clicked,q,[this]{editProfile(false);});
    QObject::connect(remove,&QPushButton::clicked,q,[this]{if(protectWorkflowProfiles())return;if(profiles.size()<=1){showError(QStringLiteral("至少保留一个连接方案。"));return;}const int removed=profileIndex;profiles.removeAt(removed);if(parkedController&&removed<parkedProfile)--parkedProfile;activateProfile(std::min(removed,int(profiles.size())-1),parkedController!=nullptr);persistProfiles();});
    QObject::connect(save,&QPushButton::clicked,q,[this]{ConnectionConfig cfg;QString error;if(!readConfig(&cfg,&error)){connectionError->setText(error);return;}profiles[profileIndex]=cfg;refreshProfiles();persistProfiles();});
    QObject::connect(imp,&QPushButton::clicked,q,[this]{if(protectWorkflowProfiles(true))return;const auto path=QFileDialog::getOpenFileName(q,QStringLiteral("导入版本化连接方案"),{},"JSON (*.json)");if(path.isEmpty())return;QVector<ConnectionConfig> loaded;QString error;if(!importProfiles(path,&loaded,&error)||loaded.isEmpty()){showError(error.isEmpty()?QStringLiteral("导入文件没有连接方案。"):error);return;}profiles=loaded;activateProfile(0);persistProfiles();});
    QObject::connect(exp,&QPushButton::clicked,q,[this]{const auto path=QFileDialog::getSaveFileName(q,QStringLiteral("导出版本化连接方案"),"profiles.json","JSON (*.json)");if(path.isEmpty())return;ConnectionConfig cfg;QString error;if(!readConfig(&cfg,&error)){showError(error);return;}auto saved=profiles;saved[profileIndex]=cfg;if(!exportProfiles(path,saved,&error))showError(error);});
    QObject::connect(refresh,&QPushButton::clicked,q,[this]{enumerate();});
    QObject::connect(connectButton,&QPushButton::clicked,q,[this]{if(c->connected()||c->connecting()){if(workflowPage->runner()->active())workflowPage->runner()->stop();c->stopPeriodic();c->stopRecording();c->stop();}else{ConnectionConfig cfg;QString error;if(!readConfig(&cfg,&error)){connectionError->setText(error);return;}if(workflowOwnsUi()){QMessageBox confirm(q);confirm.setObjectName("manualProtocolResourceConfirmation");confirm.setWindowTitle(QStringLiteral("切换活动通信"));confirm.setText(QStringLiteral("当前有工作流正在运行，建立手动连接前需先停止工作流。"));auto* proceed=confirm.addButton(QStringLiteral("停止工作流并连接"),QMessageBox::AcceptRole);auto* keep=confirm.addButton(QStringLiteral("保留工作流"),QMessageBox::RejectRole);confirm.setDefaultButton(keep);confirm.exec();if(confirm.clickedButton()!=proceed){connectionError->setText(QStringLiteral("已保留正在运行的工作流。"));return;}workflowPage->runner()->stop();}connectionError->clear();banner->hide();profiles[profileIndex]=cfg;startCurrentProfileSession(cfg);}updateState();});
    return side;
}

QWidget* MainWindow::Impl::buildManualWorkspace() {
    auto* root=named(new QWidget,"manualWorkspacePage");auto* layout=new QVBoxLayout(root);layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);
    auto* modes=named(new QWidget,"workspaceProtocolBar");modes->setFixedHeight(36);auto* row=new QHBoxLayout(modes);row->setContentsMargins(16,4,16,4);row->setSpacing(6);
    struct ModeDef { int mode; QString name; const char* id; };
    const ModeDef defs[]={
        {0, QStringLiteral("通信调试"), "rawWorkspaceMode"},
        {3, QStringLiteral("端口桥接"), "bridgeWorkspaceMode"},
        {4, QStringLiteral("Modbus"), "modbusWorkspaceMode"},
        {5, QStringLiteral("MQTT"), "mqttWorkspaceMode"},
        {1, QStringLiteral("HTTP"), "httpWorkspaceMode"},
        {2, QStringLiteral("WebSocket"), "webSocketWorkspaceMode"}
    };
    for(const auto& def:defs){
        auto* b=button(def.name,def.id);b->setCheckable(true);b->setChecked(def.mode==0);b->setProperty("segment",true);b->setFixedHeight(28);row->addWidget(b);
        workspaceModeButtons[def.mode]=b;
        QObject::connect(b,&QPushButton::clicked,q,[this,m=def.mode]{
            workspaceMode=m;workspaceModes->setCurrentIndex(m);
            for(int j=0;j<6;++j)if(workspaceModeButtons[j])workspaceModeButtons[j]->setChecked(j==m);
            if(m==3&&bridgePage)bridgePage->refreshEndpoints();
            if(m==4&&modbusPage)modbusPage->refreshSerialPorts();
            navigate(0);updateState();
        });
    }
    row->addStretch();auto* create=button(QStringLiteral("＋ 新建调试项"),"createConnection");create->setProperty("textAction",true);create->setFixedHeight(26);row->addWidget(create);QObject::connect(create,&QPushButton::clicked,q,[this]{editProfile(true);});layout->addWidget(modes);
    workspaceModes=named(new QStackedWidget,"workspaceProtocolPages");
    workspaceModes->addWidget(buildWorkspace());
    httpPage=new ProtocolDebugPage(ProtocolDebugSession::Mode::Http,&settings,q);
    webSocketPage=new ProtocolDebugPage(ProtocolDebugSession::Mode::WebSocket,&settings,q);
    bridgePage=new PortBridgePage(q);
    bridgePage->setProfilesProvider([this]{return profiles;});
    bridgePage->setActiveSessionsProvider([this]{return collectActiveSessions();});
    QObject::connect(bridgePage,&PortBridgePage::stateChanged,q,[this]{stateDirty=true;});
    modbusPage=new ui::ModbusWorkbenchPage(q);
    modbusPage->setOnSaveCommand([this](const Command& cmd){
        commands.push_back(cmd);
        refreshCommands();
        persistCommands();
        q->statusBar()->showMessage(QStringLiteral("已保存 Modbus 快捷指令：%1").arg(cmd.name),3000);
    });
    mqttPage=new ui::MqttWorkbenchPage(q);
    workspaceModes->addWidget(httpPage);
    workspaceModes->addWidget(webSocketPage);
    workspaceModes->addWidget(bridgePage);
    workspaceModes->addWidget(modbusPage);
    workspaceModes->addWidget(mqttPage);
    layout->addWidget(workspaceModes,1);
    if(httpPage) {
        auto* authentication=httpPage->authenticationSession();
        authentication->setStartGuard([this,authentication](QString* error){return prepareManualProtocol(authentication,error);});
        QObject::connect(authentication,&ProtocolDebugSession::changed,q,[this]{stateDirty=true;});
        auto* session=httpPage->backendApiSession();
        session->setStartGuard([this,session](QString* error){return prepareManualProtocol(session,error);});
        QObject::connect(session,&ProtocolDebugSession::changed,q,[this,session]{if(!session->active()&&footer&&footer->text()==QStringLiteral("正在获取后端接口定义（业务请求未发送）"))footer->setText(QStringLiteral("后端接口定义获取已结束"));stateDirty=true;});
    }
    for(auto* page:{httpPage,webSocketPage}){auto* session=page->session();session->setStartGuard([this,session](QString* error){return prepareManualProtocol(session,error);});QObject::connect(session,&ProtocolDebugSession::changed,q,[this]{stateDirty=true;});}
    return root;
}

QWidget* MainWindow::Impl::buildWorkspace() {
    auto* w=named(new QWidget,"workspacePage");auto* l=new QVBoxLayout(w);l->setContentsMargins(0,0,0,0);l->setSpacing(0);
    auto* tabStrip=named(new QWidget,"rawSessionTabStrip");tabStrip->setFixedHeight(32);auto* tabRow=new QHBoxLayout(tabStrip);tabRow->setContentsMargins(16,2,16,0);tabRow->setSpacing(6);
    sessionTabBar=named(new QTabBar,"rawSessionTabBar");sessionTabBar->setExpanding(false);sessionTabBar->setDrawBase(false);sessionTabBar->setElideMode(Qt::ElideNone);
    tabRow->addWidget(sessionTabBar);
    addSessionTabBtn=named(new QToolButton,"addSessionTabButton");addSessionTabBtn->setText(QStringLiteral("＋ 新建会话"));addSessionTabBtn->setToolTip(QStringLiteral("新建独立并发调试会话标签页（可同时连接多个串口 / TCP / UDP）"));
    tabRow->addWidget(addSessionTabBtn);tabRow->addStretch(1);
    l->addWidget(tabStrip);
    QObject::connect(addSessionTabBtn,&QToolButton::clicked,q,[this]{addSessionTab();});
    QObject::connect(sessionTabBar,&QTabBar::currentChanged,q,[this](int idx){if(!loading&&idx>=0&&idx<int(sessionTabs.size())&&idx!=currentSessionTab)loadTabState(idx);});
    QObject::connect(sessionTabBar,&QTabBar::tabCloseRequested,q,[this](int idx){closeSessionTab(idx);});
    auto* header=named(new QWidget,"rawSessionHeading");auto* head=new QHBoxLayout(header);head->setContentsMargins(18,8,18,8);head->setSpacing(10);
    auto* titles=named(new QVBoxLayout,"rawSessionTitles");titles->setSpacing(2);eyebrow=label({},"sessionEyebrow");eyebrow->hide();titles->addWidget(eyebrow);
    auto* titleRow=rowLayout();title=label({},"sessionTitle");title->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);titleRow->addWidget(title);state=label(QStringLiteral("未连接"),"connectionState");state->setFixedHeight(24);titleRow->addWidget(state);
    endpoint=label(QStringLiteral("实际本地端点：未建立"),"actualEndpoint");endpoint->setProperty("muted",true);endpoint->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);titleRow->addSpacing(6);titleRow->addWidget(endpoint,1);
    inlineStats=label(QStringLiteral("RX 0 B · TX 0 B"),"inlineStatsSummary");inlineStats->setProperty("small",true);inlineStats->setProperty("muted",true);titleRow->addWidget(inlineStats);
    titles->addLayout(titleRow);head->addLayout(titles,1);
    toggleMetrics=named(new QToolButton,"toggleMetricsButton");toggleMetrics->setText(QStringLiteral("监控指标"));toggleMetrics->setCheckable(true);toggleMetrics->setChecked(false);toggleMetrics->setToolTip(QStringLiteral("展开或收起实时速率指标卡与60秒吞吐曲线"));head->addWidget(toggleMetrics);
    QObject::connect(toggleMetrics,&QToolButton::toggled,q,[this](bool on){metricsExpanded=on;scheduleWorkspaceReflow();});
    auto* modes=named(new QWidget,"modeSwitch");modes->setFixedHeight(32);auto* modeRow=rowLayout();modeRow->setSpacing(0);modeRow->setContentsMargins(2,2,2,2);modes->setLayout(modeRow);
    ordinaryMode=button(QStringLiteral("普通调试"),"ordinaryModeButton");fastMode=button(QStringLiteral("高速采集"),"highSpeedModeButton");
    ordinaryMode->setToolTip(QStringLiteral("普通调试：全量显示接收数据（保留上限 50,000 条 / 10 MB），启用连续文本流与跨包完整解码，适合日常指令、日志与协议联调"));
    fastMode->setToolTip(QStringLiteral("高速采集：UI 抽样限流（每周期 ≤20 条、缓存上限 2,000 条 / 2 MB），暂停文本流拼接并展开吞吐监控；建议配合「开始记录」将全量原始字节无损写入 .pbc 文件"));
    for(auto* b:{ordinaryMode,fastMode}){b->setCheckable(true);b->setProperty("segment",true);modeRow->addWidget(b);}head->addWidget(modes);
    high=named(new QCheckBox(QStringLiteral("高速采集 / 抽样")),"highSpeedMode");high->hide();head->addWidget(high);
    recordButton=button(QStringLiteral("开始记录"),"recordButton");recordButton->setProperty("primary",true);head->addWidget(recordButton);l->addWidget(header);
    QObject::connect(ordinaryMode,&QPushButton::clicked,q,[this]{high->setChecked(false);updateState();});QObject::connect(fastMode,&QPushButton::clicked,q,[this]{high->setChecked(true);if(!toggleMetrics->isChecked())toggleMetrics->setChecked(true);updateState();});
    auto* strip=named(new QWidget,"metricsStrip");auto* metrics=new QHBoxLayout(strip);metrics->setContentsMargins(0,10,0,12);metrics->setSpacing(0);
    int metricIndex=0;auto metric=[&](const QString& heading,const char* name,const QString& note){auto* column=named(new QWidget,"metricColumn");auto* col=new QVBoxLayout(column);col->setContentsMargins(14,0,14,0);col->setSpacing(3);auto* headingRow=rowLayout();auto* caption=label(heading);caption->setObjectName(QString::fromLatin1(name)+"Caption");caption->setProperty("muted",true);caption->setProperty("fieldCaption",true);headingRow->addWidget(caption,1);metricTags[metricIndex]=label({},(QByteArray(name)+"Tag").constData());metricTags[metricIndex]->setProperty("metricTag",true);headingRow->addWidget(metricTags[metricIndex]);col->addLayout(headingRow);auto* v=label("0",name);v->setMinimumWidth(0);v->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);v->setMinimumHeight(32);col->addWidget(v);metricNotes[metricIndex]=label(note);metricNotes[metricIndex]->setProperty("small",true);metricNotes[metricIndex]->setProperty("muted",true);col->addWidget(metricNotes[metricIndex]);metrics->addWidget(column,1);if(++metricIndex<4){auto* separator=named(new QFrame,"metricDivider");separator->setFixedWidth(1);metrics->addWidget(separator);}return v;};
    rxMetric=metric(QStringLiteral("接收速率"),"rxRate",QStringLiteral("有效负载 · 实时统计"));rxMetric->setTextFormat(Qt::RichText);txRate=named(metricNotes[0],"txRate");txRate->setAccessibleName(QStringLiteral("发送速率"));
    ppsMetric=metric(QStringLiteral("累计接收字节"),"packetRate",QStringLiteral("应用实际收到的数据"));ppsMetric->setTextFormat(Qt::RichText);
    lossMetric=metric(QStringLiteral("测试序号缺失"),"sequenceMetric",QStringLiteral("未配置协议序号"));recordMetric=metric(QStringLiteral("原始记录"),"recordingMetric",QStringLiteral("开启后保存原始字节与索引"));
    auto* metricsContainer=named(new QWidget,"metricsContainer");auto* metricsInset=new QHBoxLayout(metricsContainer);metricsInset->setContentsMargins(18,0,18,0);metricsInset->addWidget(strip);metricsContainer->hide();l->addWidget(metricsContainer);
    trendPanel=named(new QWidget,"throughputTrendPanel");auto* trendRow=new QHBoxLayout(trendPanel);trendRow->setContentsMargins(18,8,18,8);trendRow->setSpacing(18);trend=new Trend;trendRow->addWidget(trend,1);
    auto* health=named(new QWidget,"queueHealth");health->setFixedWidth(205);auto* healthLayout=new QVBoxLayout(health);healthLayout->setContentsMargins(16,0,0,0);healthLayout->setSpacing(5);
    healthTitle=label(QStringLiteral("●  接收管线待命"),"queueHealthTitle");healthLayout->addWidget(healthTitle);
    queueStatus=label({},"queueStatus");queueStatus->setProperty("small",true);queueStatus->setProperty("muted",true);healthLayout->addWidget(queueStatus);
    queueMeter=named(new QProgressBar,"queueFill");queueMeter->setRange(0,1000);queueMeter->setTextVisible(false);queueMeter->setFixedHeight(3);healthLayout->addWidget(queueMeter);
    healthDetail=label(QStringLiteral("显示抽样不等于接收丢失"));healthDetail->setProperty("small",true);healthDetail->setProperty("muted",true);healthLayout->addWidget(healthDetail);trendRow->addWidget(health);trendPanel->hide();l->addWidget(trendPanel);
    auto* toolbar=named(new QWidget,"dataToolbar");auto* tools=new QHBoxLayout(toolbar);tools->setContentsMargins(18,0,14,0);tools->setSpacing(6);
    QPushButton* tabs[4];const QString tabNames[]={QStringLiteral("数据样本"),QStringLiteral("文本流"),QStringLiteral("接收诊断"),QStringLiteral("波形绘图")};
    for(int i=0;i<4;++i){tabs[i]=button(tabNames[i],("dataViewTab"+QByteArray::number(i)).constData());tabs[i]->setProperty("viewTab",true);tabs[i]->setCheckable(true);tabs[i]->setFixedHeight(36);tools->addWidget(tabs[i]);}tools->addStretch();
    displayFormat=combo({"HEX",QStringLiteral("文本")},"displayFormat");displayFormat->setFixedWidth(74);displayFormat->setToolTip(QStringLiteral("列表数据预览格式：HEX 或解码文本"));tools->addWidget(displayFormat);
    receiveEncoding=combo({"UTF-8","GBK","Latin-1"},"receiveEncoding");receiveEncoding->setFixedWidth(82);receiveEncoding->setToolTip(QStringLiteral("接收文本预览与文本流的字符解码编码"));tools->addWidget(receiveEncoding);
    filterKind=combo({QStringLiteral("来源"),QStringLiteral("HEX"),QStringLiteral("文本")},"filterKind");filterKind->setFixedWidth(74);filterKind->setToolTip(QStringLiteral("搜索条件：来源 / ID、HEX字节、解码文本"));tools->addWidget(filterKind);
    filter=named(new QLineEdit,"recordFilter");filter->setAccessibleName(QStringLiteral("搜索保留数据样本"));filter->setPlaceholderText(QStringLiteral("搜索字节或来源  Ctrl+K"));filter->setClearButtonEnabled(true);filter->setMinimumWidth(90);filter->setMaximumWidth(200);tools->addWidget(filter,1);
    paused=named(new QCheckBox(QStringLiteral("暂停")),"pauseDisplay");paused->setAccessibleName(QStringLiteral("暂停显示"));paused->setToolTip(QStringLiteral("暂停显示，接收与记录继续"));tools->addWidget(paused);
    auto* clear=button(QStringLiteral("清空显示"),"clearDisplay");auto* reset=button(QStringLiteral("重置统计"),"resetStatistics");for(auto* b:{clear,reset}){b->setProperty("iconOnly",true);b->setFixedSize(26,26);tools->addWidget(b);}
    toggleInspector=named(new QToolButton,"toggleInspectorButton");toggleInspector->setText(QStringLiteral("侧栏"));toggleInspector->setCheckable(true);toggleInspector->setChecked(true);toggleInspector->setToolTip(QStringLiteral("显示或收起右侧字节详情 / 快捷指令 / 采集设置面板"));tools->addWidget(toggleInspector);
    l->addWidget(toolbar);
    banner=label({},"runtimeBanner");banner->setWordWrap(true);banner->setProperty("error",true);banner->hide();l->addWidget(banner);
    dataSplitter=named(new QSplitter(Qt::Horizontal),"dataSplitter");dataSplitter->setHandleWidth(1);dataSplitter->setChildrenCollapsible(false);
    auto* recordsPanel=new QWidget;auto* recordLayout=new QVBoxLayout(recordsPanel);recordLayout->setContentsMargins(0,0,0,0);recordLayout->setSpacing(0);
    noticeBar=named(new QWidget,"displayNoticeBar");auto* noticeRow=new QHBoxLayout(noticeBar);noticeRow->setContentsMargins(18,5,14,5);noticeRow->setSpacing(8);
    notice=label({},"displayNotice");notice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);notice->setWordWrap(true);noticeRow->addWidget(notice,1);
    highSpeedRecordAction=button(QStringLiteral("一键开启 .pbc 录制"),"highSpeedRecordAction");highSpeedRecordAction->setProperty("compact",true);highSpeedRecordAction->setFixedHeight(24);highSpeedRecordAction->hide();noticeRow->addWidget(highSpeedRecordAction);
    exitHighSpeedAction=button(QStringLiteral("切回普通调试"),"exitHighSpeedAction");exitHighSpeedAction->setProperty("compact",true);exitHighSpeedAction->setFixedHeight(24);exitHighSpeedAction->hide();noticeRow->addWidget(exitHighSpeedAction);
    QObject::connect(highSpeedRecordAction,&QPushButton::clicked,q,[this]{toggleRecording();});
    QObject::connect(exitHighSpeedAction,&QPushButton::clicked,q,[this]{high->setChecked(false);updateState();});
    noticeBar->hide();recordLayout->addWidget(noticeBar);
    dataTabs=named(new QTabWidget,"dataTabs");dataTabs->tabBar()->hide();
    table=named(new design::RecordView,"recordTable");table->setAccessibleName(QStringLiteral("真实收发记录"));model=new RecordModel(q);proxy=new RecordFilter(q);proxy->setSourceModel(model);table->setModel(proxy);table->setItemDelegate(new design::RecordDelegate(table));table->setMouseTracking(true);table->setSelectionBehavior(QAbstractItemView::SelectRows);table->setSelectionMode(QAbstractItemView::SingleSelection);table->setEditTriggers(QAbstractItemView::NoEditTriggers);table->setShowGrid(false);table->setAlternatingRowColors(false);table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(28);
    table->horizontalHeader()->setStretchLastSection(true);table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);table->horizontalHeader()->setFixedHeight(30);table->setMinimumHeight(100);table->setColumnWidth(0,50);table->setColumnWidth(1,112);table->setColumnWidth(2,56);table->setColumnWidth(3,145);table->setColumnWidth(4,68);dataTabs->addTab(table,QStringLiteral("数据样本"));
    auto* textPanel=new QWidget;auto* textLayout=new QVBoxLayout(textPanel);textLayout->setContentsMargins(12,6,12,6);auto* textTools=rowLayout();
    auto* rxLegend=label(QStringLiteral("▼ RX 接收"),"textRxLegend");auto* txLegend=label(QStringLiteral("▲ TX 发送"),"textTxLegend");textTools->addWidget(rxLegend);textTools->addWidget(txLegend);textTools->addStretch();
    pureStream=named(new QCheckBox(QStringLiteral("纯净终端")),"pureStreamMode");pureStream->setToolTip(QStringLiteral("隐藏每块接收/发送包头，连续拼接终端输出（适合串口 Shell / AT 日志）"));textTools->addWidget(pureStream);
    interactiveShell=named(new QCheckBox(QStringLiteral("交互终端")),"interactiveShellMode");interactiveShell->setToolTip(QStringLiteral("开启后，在文本流内敲击键盘直接实时发送到当前设备（回车/退格/方向键/Ctrl+C）；默认关闭"));textTools->addWidget(interactiveShell);
    textFormat=combo({QStringLiteral("文本原文"),QStringLiteral("HEX · 16字节/行"),QStringLiteral("JSON 格式化")},"textPreviewFormat");textFormat->setMinimumWidth(145);textFormat->setToolTip(QStringLiteral("格式化保留的样本。JSON 仅格式化完整有效的对象/数组；无效或跨读取块内容保留原文。"));textTools->addWidget(textFormat);textLayout->addLayout(textTools);
    streamView=named(new QPlainTextEdit,"normalStreamView");streamView->setAccessibleName(QStringLiteral("收发分色文本预览"));streamView->setReadOnly(true);streamView->setFont(fixedFont());streamView->document()->setMaximumBlockCount(10000);streamView->setPlaceholderText(QStringLiteral("接收或发送后显示内容；RX 为绿色，TX 为橙色。"));textLayout->addWidget(streamView);dataTabs->addTab(textPanel,QStringLiteral("文本预览"));
    QObject::connect(textFormat,&QComboBox::currentIndexChanged,q,[this]{renderTextPreview();});
    QObject::connect(pureStream,&QCheckBox::toggled,q,[this](bool on){model->setPureStream(on);renderTextPreview();});
    QObject::connect(interactiveShell,&QCheckBox::toggled,q,[this](bool on){streamView->setTextInteractionFlags(on?(Qt::TextSelectableByMouse|Qt::TextSelectableByKeyboard):Qt::TextSelectableByMouse);if(on)streamView->setFocus();});
    QObject::connect(receiveEncoding,&QComboBox::currentTextChanged,q,[this](const QString& enc){model->setTextEncoding(enc);ansiParser.reset();streamView->clear();streamOmittedCharacters=0;if(!c->highSpeed())appendTextSegments(model->takeStreamSegments());else model->takeStreamSegments();proxy->invalidate();});
    auto* diagnosticPanel=named(new QWidget,"diagnosticsPanel");auto* dl=new QVBoxLayout(diagnosticPanel);dl->setContentsMargins(22,10,22,10);dl->setSpacing(3);auto* diagnosticHeading=label(QStringLiteral("接收与记录诊断"));diagnosticHeading->setProperty("diagnosticHeading",true);dl->addWidget(diagnosticHeading);auto* diagnosticNote=label(QStringLiteral("核对实际接收、截断、记录与显示。只有启用报文序号分析才能检查序号缺失。"));diagnosticNote->setProperty("muted",true);diagnosticNote->setWordWrap(true);dl->addWidget(diagnosticNote);
    const QString stages[]={QStringLiteral("应用接收"),QStringLiteral("接收截断"),QStringLiteral("应用队列"),QStringLiteral("原始记录"),QStringLiteral("显示抽样")};const QString descriptions[]={QStringLiteral("本地实际读到的字节"),QStringLiteral("UDP 接收缓冲不足事件，独立累计"),QStringLiteral("明确归因的应用丢弃"),QStringLiteral("队列与磁盘写入结果"),QStringLiteral("有界保留，省略不代表网络丢失")};
    for(int i=2;i<7;++i){auto* stage=named(new QWidget,"diagnosticStage");auto* row=new QHBoxLayout(stage);row->setContentsMargins(2,2,2,2);row->setSpacing(10);auto* ordinal=label(QString::number(i-1).rightJustified(2,'0'));ordinal->setProperty("muted",true);ordinal->setFont(design::font(10,true));row->addWidget(ordinal);auto* caption=new QVBoxLayout;caption->setSpacing(0);caption->addWidget(label(stages[i-2]));auto* description=label(descriptions[i-2]);description->setProperty("small",true);caption->addWidget(description);row->addLayout(caption,1);diagnosticValues[i]=label(QStringLiteral("未知"),("diagnosticValue"+QByteArray::number(i)).constData());diagnosticValues[i]->setAlignment(Qt::AlignRight|Qt::AlignVCenter);diagnosticValues[i]->setFont(design::font(11,true));row->addWidget(diagnosticValues[i]);dl->addWidget(stage);}
    diagnostics=label({},"diagnosticsSummary");diagnostics->setWordWrap(true);diagnostics->setTextInteractionFlags(Qt::TextSelectableByKeyboard|Qt::TextSelectableByMouse);diagnostics->hide();auto* details=named(new QToolButton,"diagnosticDetails");details->setText(QStringLiteral("完整计数与说明"));details->setCheckable(true);details->setArrowType(Qt::RightArrow);details->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);QObject::connect(details,&QToolButton::toggled,diagnostics,&QLabel::setVisible);QObject::connect(details,&QToolButton::toggled,q,[details](bool expanded){details->setArrowType(expanded?Qt::DownArrow:Qt::RightArrow);});dl->addWidget(details,0,Qt::AlignLeft);dl->addWidget(diagnostics);dl->addStretch();dataTabs->addTab(scrollPanel(diagnosticPanel),QStringLiteral("接收诊断"));
    waveformPlot=new ui::WaveformPlotWidget;
    waveformPlot->setOnSourceModeChanged([this](AnalysisSourceMode mode){analysisPipeline.setPlotMode(mode);});
    waveformPlot->setOnExitReplay([this]{cancelReplayJob();clearParserLiveBoard();analysisPipeline.resetStreamDecoders();analysisPipeline.attach(c);});
    dataTabs->addTab(waveformPlot,QStringLiteral("波形绘图"));
    recordLayout->addWidget(dataTabs,1);
    for(int i=0;i<4;++i){QObject::connect(tabs[i],&QPushButton::clicked,q,[this,i,b=tabs[i]]{dataTabs->setCurrentIndex(i);b->setChecked(true);});}QObject::connect(dataTabs,&QTabWidget::currentChanged,q,[this](int current){for(int i=0;i<4;++i)if(auto* tb=q->findChild<QPushButton*>(QStringLiteral("dataViewTab%1").arg(i)))tb->setChecked(current==i);});tabs[0]->setChecked(true);
    auto* bottomWidget=named(new QWidget,"recordFooter");auto* bottom=new QHBoxLayout(bottomWidget);bottom->setContentsMargins(22,0,16,0);bottom->setSpacing(10);bottomWidget->setMinimumHeight(31);
    retained=label({},"retainedSamples");retained->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);bottom->addWidget(retained,1);autoScroll=named(new QCheckBox(QStringLiteral("自动滚动")),"autoScroll");autoScroll->setChecked(true);bottom->addWidget(autoScroll);auto* copy=button(QStringLiteral("复制原始 HEX"),"copyRecord");copy->setProperty("iconOnly",true);copy->setFixedSize(24,24);bottom->addWidget(copy);auto* exportButton=button(QStringLiteral("导出显示样本"),"exportSamples");exportButton->setProperty("textAction",true);bottom->addWidget(exportButton);sampleExportButton=exportButton;cancelSamples=button(QStringLiteral("取消样本导出"),"cancelSampleExport");cancelSamples->hide();bottom->addWidget(cancelSamples);QObject::connect(cancelSamples,&QPushButton::clicked,q,[this]{if(sampleJob)sampleJob->cancel.store(true,std::memory_order_relaxed);});recordLayout->addWidget(bottomWidget);
    auto* inspectorWidget=buildInspector();
    dataSplitter->addWidget(recordsPanel);dataSplitter->addWidget(inspectorWidget);dataSplitter->setCollapsible(0,false);dataSplitter->setCollapsible(1,true);dataSplitter->setStretchFactor(0,1);dataSplitter->setStretchFactor(1,0);dataSplitter->setSizes({880,340});
    QObject::connect(toggleInspector,&QToolButton::toggled,q,[this,inspectorWidget](bool visible){inspectorWidget->setVisible(visible);});
    workspaceSplitter=named(new QSplitter(Qt::Vertical),"workspaceSplitter");workspaceSplitter->setHandleWidth(6);workspaceSplitter->setAccessibleName(QStringLiteral("拖动调整接收区和发送编辑区高度"));workspaceSplitter->setToolTip(QStringLiteral("拖动分隔条调整发送编辑区大小"));
    dataSplitter->setMinimumHeight(100);workspaceSplitter->addWidget(dataSplitter);workspaceSplitter->addWidget(buildComposer());workspaceSplitter->setCollapsible(0,true);workspaceSplitter->setCollapsible(1,false);workspaceSplitter->setStretchFactor(0,3);workspaceSplitter->setStretchFactor(1,1);workspaceSplitter->setSizes({480,260});l->addWidget(workspaceSplitter,1);
    QObject::connect(workspaceSplitter,&QSplitter::splitterMoved,this,[this]{const bool expanded=workspaceSplitter->sizes().front()==0;const QSignalBlocker block(expandComposer);expandComposer->setChecked(expanded);expandComposer->setText(expanded?QStringLiteral("收起编辑"):QStringLiteral("展开编辑"));expandComposer->setArrowType(expanded?Qt::DownArrow:Qt::UpArrow);if(!expanded)composerSplitSizes=workspaceSplitter->sizes();const bool detailed=metricsExpanded&&q->height()>=760&&!expanded;trendPanel->setVisible(detailed);q->findChild<QWidget*>("metricsContainer")->setVisible(detailed);if(inlineStats)inlineStats->setVisible(!detailed);});
    QObject::connect(filter,&QLineEdit::textChanged,q,[this]{proxy->setQuery(filter->text(),filterKind->currentIndex());inspect();});QObject::connect(filterKind,&QComboBox::currentIndexChanged,q,[this]{proxy->setQuery(filter->text(),filterKind->currentIndex());inspect();});
    QObject::connect(displayFormat,&QComboBox::currentIndexChanged,q,[this](int i){model->setText(i==1);});
    QObject::connect(paused,&QCheckBox::toggled,q,[this](bool v){c->setDisplayPaused(v);if(!v)model->resetDecoders();updateState();});
    QObject::connect(high,&QCheckBox::toggled,q,[this](bool v){c->setHighSpeed(v);model->resetDecoders();streamView->clear();lastDisplaySequence=0;streamOmittedCharacters=0;if(v&&dataTabs->currentIndex()==1)dataTabs->setCurrentIndex(0);else if(!v)renderTextPreview();updateState();snapshot(true);});
    QObject::connect(clear,&QPushButton::clicked,q,[this]{c->clearDisplay();model->clear();ansiParser.reset();streamView->clear();lastDisplaySequence=0;streamOmittedCharacters=0;inspect();snapshot();});
    QObject::connect(reset,&QPushButton::clicked,q,[this]{c->resetStatistics();trend->clear();snapshot();});QObject::connect(table->selectionModel(),&QItemSelectionModel::currentRowChanged,q,[this]{inspect();});
    QObject::connect(table->selectionModel(),&QItemSelectionModel::selectionChanged,q,[this]{inspect();});
    bindModelSignals(model);
    QObject::connect(proxy,&QAbstractItemModel::modelReset,q,[this]{table->clearSelection();table->setCurrentIndex({});inspect();});
    QObject::connect(proxy,&QAbstractItemModel::rowsRemoved,q,[this]{inspect();});
    QObject::connect(proxy,&QAbstractItemModel::layoutChanged,q,[this]{inspect();});
    QObject::connect(copy,&QPushButton::clicked,q,[this]{const auto* r=model->record(proxy->mapToSource(table->currentIndex()).row());if(r)QApplication::clipboard()->setText(hexBytes(recordBytes(*r)));});
    QObject::connect(exportButton,&QPushButton::clicked,q,[this]{exportSamples();});QObject::connect(recordButton,&QPushButton::clicked,q,[this]{toggleRecording();});return w;
}

QWidget* MainWindow::Impl::buildInspector() {
    auto* tabs=named(new QTabWidget,"inspectorTabs");tabs->setMinimumWidth(275);tabs->setMaximumWidth(760);
    auto* bytes=named(new QWidget,"bytePanel");auto* bl=new QVBoxLayout(bytes);bl->setContentsMargins(10,8,10,8);bl->setSpacing(6);
    byteSummary=label(QStringLiteral("未选择记录"),"selectedByteSummary");byteSummary->setTextFormat(Qt::RichText);byteSummary->setWordWrap(true);bl->addWidget(byteSummary);
    auto* contentHeading=rowLayout();contentHeading->addWidget(label(QStringLiteral("字节页")));bytePage=spin(1,1,1,"bytePage");bytePage->setEnabled(false);bytePage->setAccessibleName(QStringLiteral("完整字节分页，每页 4096 字节"));contentHeading->addWidget(bytePage,1);
    auto* expandBytes=button(QStringLiteral("完整查看"),"expandInspectorBytes");expandBytes->setProperty("compact",true);expandBytes->setFixedHeight(24);expandBytes->setEnabled(false);expandBytes->setToolTip(QStringLiteral("在可缩放弹窗中查看该条记录的完整字节（HEX / ASCII / UTF-8 / GBK，不分页截断）"));contentHeading->addWidget(expandBytes);
    auto* copyBytes=button(QStringLiteral("复制所选记录完整原始 HEX"),"copyInspectorBytes");copyBytes->setProperty("iconOnly",true);copyBytes->setFixedSize(24,24);copyBytes->setEnabled(false);contentHeading->addWidget(copyBytes);bl->addLayout(contentHeading);
    auto* views=named(new QTabWidget,"byteFormatTabs");views->setMinimumHeight(180);views->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    auto* hexPanel=new QWidget;auto* hexLayout=new QHBoxLayout(hexPanel);hexLayout->setContentsMargins(0,4,0,0);hexLayout->setSpacing(4);
    auto byteEditor=[&](const char* name){auto* view=named(new QPlainTextEdit,name);view->setReadOnly(true);view->setLineWrapMode(QPlainTextEdit::NoWrap);view->setFont(design::font(12,true));return view;};
    byteOffsets=byteEditor("byteOffsets");byteOffsets->setFixedWidth(48);byteOffsets->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);byteOffsets->setAccessibleName(QStringLiteral("当前页字节偏移"));hexLayout->addWidget(byteOffsets);
    byteView=byteEditor("byteInspector");byteView->setAccessibleName(QStringLiteral("完整 HEX，按 4096 字节分页，页内可滚动"));hexLayout->addWidget(byteView,1);views->addTab(hexPanel,"HEX");
    byteAscii=byteEditor("byteAscii");byteAscii->setLineWrapMode(QPlainTextEdit::WidgetWidth);byteAscii->setAccessibleName(QStringLiteral("完整 ASCII，按 4096 字节分页，页内可滚动；非可打印字节显示点"));byteAscii->setToolTip(QStringLiteral("ASCII 只显示可打印单字节字符；中文请切换 UTF-8 或 GBK 页签。"));views->addTab(byteAscii,"ASCII");
    byteUtf8=byteEditor("byteUtf8");byteUtf8->setLineWrapMode(QPlainTextEdit::WidgetWidth);byteUtf8->setAccessibleName(QStringLiteral("UTF-8 文本，中文与完整字符分页；无效字节提示编码错误"));views->addTab(byteUtf8,"UTF-8");
    byteGbk=byteEditor("byteGbk");byteGbk->setLineWrapMode(QPlainTextEdit::WidgetWidth);byteGbk->setAccessibleName(QStringLiteral("GBK (CP936) 文本，适合国内工控与单片机中文输出"));views->addTab(byteGbk,"GBK");
    views->setTabToolTip(1,QStringLiteral("逐字节 ASCII，中文等非 ASCII 字节显示点"));views->setTabToolTip(2,QStringLiteral("UTF-8 解码，可阅读中文；不改变原始字节"));views->setTabToolTip(3,QStringLiteral("GBK (CP936) 解码，适合 MCU / 工控串口中文"));views->setCurrentIndex(1);bl->addWidget(views,1);
    byteTextStatus=label(QStringLiteral("中文请查看 UTF-8 或 GBK；ASCII 的点表示非可打印字节。"),"byteTextStatus");byteTextStatus->setWordWrap(true);byteTextStatus->setProperty("small",true);bl->addWidget(byteTextStatus);
    QObject::connect(byteView->verticalScrollBar(),&QScrollBar::valueChanged,byteOffsets->verticalScrollBar(),&QScrollBar::setValue);
    byteRange=label(QStringLiteral("选择记录后显示字节范围"),"byteRange");byteRange->setWordWrap(true);byteRange->setProperty("small",true);bl->addWidget(byteRange);
    QObject::connect(byteOffsets->verticalScrollBar(),&QScrollBar::valueChanged,byteView->verticalScrollBar(),&QScrollBar::setValue);
    QObject::connect(bytePage,&QSpinBox::valueChanged,q,[this]{inspect();revealByteText();});
    QObject::connect(views,&QTabWidget::currentChanged,q,[this](int index){if(index==2)revealByteText();});tabs->addTab(named(scrollPanel(bytes),"byteDetailsScroll"),QStringLiteral("字节详情"));
    QObject::connect(copyBytes,&QPushButton::clicked,q,[this]{const auto* r=model->record(proxy->mapToSource(table->currentIndex()).row());if(r)QApplication::clipboard()->setText(hexBytes(recordBytes(*r)));});
    QObject::connect(expandBytes,&QPushButton::clicked,q,[this,views]{
        const auto source=proxy->mapToSource(table->currentIndex()).siblingAtColumn(0);
        const auto* r=source.isValid()&&table->selectionModel()->hasSelection()?model->record(source.row()):nullptr;
        if(!r)return;
        ui::showFullByteDetailDialog(q,*r,recordDirection(r->direction),endpointText(r->peer),views->currentIndex());
    });
    auto* capture=named(new QWidget,"capturePanel");auto* cl=new QVBoxLayout(capture);cl->setContentsMargins(12,10,12,10);auto* text=label(QStringLiteral("原始二进制记录\n保留来源、方向及 UDP 边界。记录独立于显示。"));text->setWordWrap(true);cl->addWidget(text);
    recordFields=new QWidget;auto* f=new QFormLayout(recordFields);f->setContentsMargins(0,0,0,0);f->setRowWrapPolicy(QFormLayout::WrapAllRows);f->setVerticalSpacing(8);
    const auto defaultDir=QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath("PortBridge/Captures");
    recordDirectory=named(new QLineEdit(settings.value("capture/directory",defaultDir).toString()),"recordDirectory");auto* dirRow=rowLayout();dirRow->addWidget(recordDirectory,1);auto* pick=button(QStringLiteral("…"),"chooseRecordDirectory");pick->setToolTip(QStringLiteral("选择真实采集目录"));dirRow->addWidget(pick);buddy(f,QStringLiteral("保存目录"),panel(dirRow));
    rotation=spin(1,4096,settings.value("capture/rotation",1024).toInt(),"recordRotationMiB");rotation->setSuffix(" MiB");
    duration=spin(0,86400,settings.value("capture/duration",0).toInt(),"recordDurationSeconds");duration->setSpecialValueText(QStringLiteral("手动停止"));duration->setSuffix(" s");
    auto* strategy=rowLayout();for(const auto& entry:{qMakePair(QStringLiteral("文件轮转"),static_cast<QWidget*>(rotation)),qMakePair(QStringLiteral("采集时长"),static_cast<QWidget*>(duration))}){auto* col=new QVBoxLayout;col->setSpacing(5);auto* caption=label(entry.first);caption->setBuddy(entry.second);entry.second->setAccessibleName(entry.first);col->addWidget(caption);col->addWidget(entry.second);strategy->addLayout(col,1);}f->addRow(panel(strategy));
    recordQueue=spin(1,1024,settings.value("capture/queueMiB",128).toInt(),"recordQueueMiB");recordQueue->setSuffix(" MiB");buddy(f,QStringLiteral("记录队列上限"),recordQueue);cl->addWidget(recordFields);
    capacity=label({},"recordCapacityEstimate");capacity->setWordWrap(true);cl->addWidget(capacity);storage=label({},"storageFacts");storage->setWordWrap(true);cl->addWidget(storage);
    auto* warning=label(QStringLiteral("持续写入能力：未知（未测量）\n容量按当前有效负载估算，未计文件索引开销。"));warning->setWordWrap(true);warning->setProperty("muted",true);warning->setProperty("small",true);cl->addWidget(warning);cl->addStretch();tabs->addTab(scrollPanel(capture),QStringLiteral("采集设置"));
    auto* quickDrawer=named(new QWidget,"quickSendPanel");auto* qdl=new QVBoxLayout(quickDrawer);qdl->setContentsMargins(10,8,10,8);qdl->setSpacing(6);
    auto* qdHead=rowLayout();auto* qdNote=label(QStringLiteral("支持勾选多条顺序连发与批处理"));qdNote->setProperty("small",true);qdNote->setProperty("muted",true);qdHead->addWidget(qdNote,1);
    quickBatchScriptButton=button(QStringLiteral("多行批处理"),"quickBatchScriptButton");quickBatchScriptButton->setProperty("textAction",true);quickBatchScriptButton->setToolTip(QStringLiteral("粘贴多行指令清单（支持 # 注释、@delay 延时、{{变量}}）按序执行"));qdHead->addWidget(quickBatchScriptButton);
    auto* qdAdd=button(QStringLiteral("＋ 添加"),"quickDrawerAdd");qdAdd->setProperty("textAction",true);qdHead->addWidget(qdAdd);qdl->addLayout(qdHead);
    quickGroupFilter=combo({QStringLiteral("全部分组")},"quickGroupFilter");quickGroupFilter->setToolTip(QStringLiteral("按分组筛选快捷指令，或选择「全部分组」按分组折叠展示"));qdl->addWidget(quickGroupFilter);
    quickVarsInput=named(new QLineEdit,"quickVarsInput");quickVarsInput->setPlaceholderText(QStringLiteral("快捷变量：如 addr=01, reg=00 02（用于 {{变量}}）"));quickVarsInput->setClearButtonEnabled(true);qdl->addWidget(quickVarsInput);
    auto* qdBatchBar=rowLayout();
    quickSelectAll=named(new QCheckBox(QStringLiteral("全选")),"quickSelectAll");qdBatchBar->addWidget(quickSelectAll);
    quickBatchLoop=named(new QCheckBox(QStringLiteral("循环")),"quickBatchLoop");quickBatchLoop->setToolTip(QStringLiteral("按序发完已勾选指令后自动循环轮询"));qdBatchBar->addWidget(quickBatchLoop);
    qdBatchBar->addStretch();
    quickBatchRunButton=button(QStringLiteral("▶ 连发勾选"),"quickBatchRunButton");quickBatchRunButton->setProperty("primary",true);quickBatchRunButton->setFixedHeight(26);qdBatchBar->addWidget(quickBatchRunButton);
    qdl->addLayout(qdBatchBar);
    quickBatchStatus=label(QStringLiteral("勾选多条指令后点击「▶ 连发勾选」"),"quickBatchStatus");quickBatchStatus->setProperty("small",true);quickBatchStatus->setProperty("muted",true);quickBatchStatus->setWordWrap(true);qdl->addWidget(quickBatchStatus);
    QObject::connect(qdAdd,&QPushButton::clicked,q,[this]{editCommand(true);});
    QObject::connect(quickGroupFilter,&QComboBox::currentIndexChanged,q,[this]{selectedQuickGroup=quickGroupFilter->currentData().toString();refreshCommands();});
    QObject::connect(quickBatchScriptButton,&QPushButton::clicked,q,[this]{startBatchScriptRunner();});
    QObject::connect(quickBatchRunButton,&QPushButton::clicked,q,[this]{if(batchRunning)stopBatchSend(QStringLiteral("已手动停止批量发送"));else startBatchCheckedCommands();});
    QObject::connect(quickSelectAll,&QCheckBox::clicked,q,[this](bool checked){
        for(auto& cmd:commands){
            const QString g=cmd.group.trimmed();
            const bool match=selectedQuickGroup.isEmpty()||(selectedQuickGroup==QStringLiteral("__ungrouped__")?g.isEmpty():g==selectedQuickGroup);
            if(match)cmd.batchChecked=checked;
        }
        refreshCommands();persistCommands();
    });
    quickDrawerList=named(new design::LibraryList(design::Icon::Terminal,QStringLiteral("暂无快捷指令"),QStringLiteral("点击“＋ 添加”保存指令，或用“多行批处理”批量下发")),"quickDrawerList");
    quickDrawerList->setAccessibleName(QStringLiteral("工作台快捷指令列表"));qdl->addWidget(quickDrawerList,1);
    tabs->addTab(quickDrawer,QStringLiteral("快捷指令"));
    auto* autoReplyPanel=named(new QWidget,"autoReplyPanel");auto* arl=new QVBoxLayout(autoReplyPanel);arl->setContentsMargins(10,10,10,10);arl->setSpacing(8);
    auto* arHead=rowLayout();autoReplyMasterCheck=named(new QCheckBox(QStringLiteral("启用自动应答")),"autoReplyEnabled");autoReplyMasterCheck->setToolTip(QStringLiteral("按顺序匹配收到的完整数据帧，自动回发指定报文（适合模拟从机 / 心跳应答）"));arHead->addWidget(autoReplyMasterCheck);
    autoReplyCountLabel=label(QStringLiteral("已应答 0"),"autoReplyCountLabel");autoReplyCountLabel->setProperty("small",true);autoReplyCountLabel->setProperty("muted",true);arHead->addWidget(autoReplyCountLabel,1);
    auto* arAdd=button(QStringLiteral("＋ 规则"),"autoReplyAdd");arAdd->setProperty("textAction",true);arHead->addWidget(arAdd);arl->addLayout(arHead);
    QObject::connect(autoReplyMasterCheck,&QCheckBox::toggled,q,[this]{syncAutoReplyToControllers();updateState();});
    QObject::connect(arAdd,&QPushButton::clicked,q,[this]{editAutoReplyRule(true);});
    autoReplyList=named(new design::LibraryList(design::Icon::Terminal,QStringLiteral("暂无自动应答规则"),QStringLiteral("点击“＋ 规则”配置特征帧匹配与延时自动回复")),"autoReplyList");
    autoReplyList->setAccessibleName(QStringLiteral("自动应答规则列表"));arl->addWidget(autoReplyList,1);
    tabs->addTab(autoReplyPanel,QStringLiteral("自动应答"));
    parserPanel=new ui::ProtocolParserPanel;
    ui::ProtocolParserPanel::Callbacks ppCb;
    ppCb.onMasterToggled=[this](bool on){analysisPipeline.setRulesEnabled(on);};
    ppCb.onLoadPresets=[this]{
        const auto presets=builtinProtocolParserPresets();
        int added=0;
        for(const auto& p:presets){
            const bool exists=std::any_of(parserRules.begin(),parserRules.end(),[&](const ProtocolParserRule& r){return r.name==p.name;});
            if(!exists){parserRules.push_back(p);++added;}
        }
        QString err;if(saveProtocolParserRules(parserRules,&err))corruptedAssets.remove(QStringLiteral("parser-rules.json"));else if(!err.isEmpty())showError(err);
        refreshParserRules();
        q->statusBar()->showMessage(added?QStringLiteral("已载入 %1 条常用协议解析预设规则").arg(added):QStringLiteral("常用预设规则已全部存在"),3000);
    };
    ppCb.onAddRule=[this]{editParserRule(true);};
    ppCb.onEditRule=[this](int i){editParserRule(false,i);};
    ppCb.onDeleteRule=[this](int i){
        if(i>=0&&i<parserRules.size()){
            parserRules.removeAt(i);
            QString err;if(saveProtocolParserRules(parserRules,&err))corruptedAssets.remove(QStringLiteral("parser-rules.json"));else if(!err.isEmpty())showError(err);
            refreshParserRules();
        }
    };
    ppCb.onRuleEnabledToggled=[this](int i,bool on){
        if(i>=0&&i<parserRules.size()){
            parserRules[i].enabled=on;
            analysisPipeline.setRules(parserRules);
            QString err;if(saveProtocolParserRules(parserRules,&err))corruptedAssets.remove(QStringLiteral("parser-rules.json"));
        }
    };
    parserPanel->setCallbacks(std::move(ppCb));
    tabs->addTab(parserPanel,QStringLiteral("协议解析"));
    QObject::connect(pick,&QPushButton::clicked,q,[this]{const auto path=QFileDialog::getExistingDirectory(q,QStringLiteral("采集目录"),recordDirectory->text());if(!path.isEmpty())recordDirectory->setText(path);});
    QObject::connect(recordDirectory,&QLineEdit::textChanged,q,[this]{updateStorage();});return tabs;
}

QWidget* MainWindow::Impl::buildComposer() {
    auto* w=new design::soft::Panel;w->setObjectName("composer");auto* l=new QVBoxLayout(w);l->setContentsMargins(22,8,22,6);l->setSpacing(4);l->setSizeConstraint(QLayout::SetMinimumSize);
    auto* heading=rowLayout();auto* composerIcon=named(new QLabel,"composerIcon");composerIcon->setFixedSize(14,14);heading->addWidget(composerIcon);heading->addWidget(label(QStringLiteral("发送数据")),1);
    clientTarget=combo({},"serverClientTarget");clientTarget->setMinimumWidth(140);heading->addWidget(clientTarget);
    broadcast=named(new QCheckBox(QStringLiteral("广播所有客户端")),"serverBroadcast");heading->addWidget(broadcast);disconnectClient=button(QStringLiteral("断开客户端"),"disconnectClient");heading->addWidget(disconnectClient);
    expandComposer=named(new QToolButton,"expandComposer");expandComposer->setText(QStringLiteral("展开编辑"));expandComposer->setCheckable(true);expandComposer->setArrowType(Qt::UpArrow);expandComposer->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);expandComposer->setAccessibleName(QStringLiteral("展开或收起发送编辑区"));expandComposer->setToolTip(QStringLiteral("展开编辑区并暂时收起速率统计；不改变连接、接收或发送内容"));heading->addWidget(expandComposer);QObject::connect(expandComposer,&QToolButton::toggled,this,[this](bool expanded){setComposerExpanded(expanded);});
    sendFileButton=button(QStringLiteral("发送文件…"),"sendFileButton");sendFileButton->setProperty("textAction",true);sendFileButton->setToolTip(QStringLiteral("向当前连接分包发送原始文件或执行 XMODEM-128 / XMODEM-1K (CRC) 固件传输"));heading->addWidget(sendFileButton);QObject::connect(sendFileButton,&QPushButton::clicked,q,[this]{openFileTransferDialog();});
    auto* commandLink=button(QStringLiteral("命令库"),"composerCommands");commandLink->setProperty("textAction",true);heading->addWidget(commandLink);QObject::connect(commandLink,&QPushButton::clicked,q,[this]{navigate(2);});l->addLayout(heading);
    fileTransferBar=named(new QWidget,"fileTransferBar");auto* ftRow=rowLayout();ftRow->setSpacing(8);fileTransferBar->setLayout(ftRow);
    fileTransferStatus=label({},"fileTransferStatus");fileTransferStatus->setProperty("small",true);fileTransferStatus->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);ftRow->addWidget(fileTransferStatus,1);
    fileTransferProgress=named(new QProgressBar,"fileTransferProgress");fileTransferProgress->setRange(0,1000);fileTransferProgress->setTextVisible(false);fileTransferProgress->setFixedSize(140,6);ftRow->addWidget(fileTransferProgress);
    fileTransferCancel=button(QStringLiteral("取消传输"),"fileTransferCancel");fileTransferCancel->setProperty("compact",true);fileTransferCancel->setFixedHeight(22);ftRow->addWidget(fileTransferCancel);
    QObject::connect(fileTransferCancel,&QPushButton::clicked,q,[this]{if(fileTransfer)fileTransfer->cancel();});
    fileTransferBar->hide();l->addWidget(fileTransferBar);
    udpSendFields=named(new QWidget,"udpSendFields");udpTargetLayout=rowLayout();udpSendFields->setLayout(udpTargetLayout);
    auto* targetCaption=label(QStringLiteral("UDP 发送目标"));targetCaption->setProperty("sectionHeading",true);udpTargetLayout->addWidget(targetCaption);
    udpTargetStatus=label({},"udpTargetStatus");udpTargetStatus->setWordWrap(true);udpTargetStatus->setMinimumWidth(110);udpTargetStatus->setMaximumWidth(160);udpTargetStatus->setProperty("muted",true);udpTargetLayout->addWidget(udpTargetStatus);l->addWidget(udpSendFields);
    QObject::connect(remoteAddress,&QLineEdit::textChanged,q,[this]{if(sendButton)validateSend();});QObject::connect(remotePort,&QSpinBox::valueChanged,q,[this]{if(sendButton)validateSend();});
    auto* body=named(new QVBoxLayout,"rawComposerBody");body->setSpacing(8);sendFields=named(new QWidget,"sendEditor");sendFields->setMinimumHeight(120);auto* editorLayout=new QVBoxLayout(sendFields);editorLayout->setContentsMargins(0,0,0,0);editorLayout->setSpacing(0);
    sendInput=named(new QPlainTextEdit,"sendInput");sendInput->setAccessibleName(QStringLiteral("待发送原文"));sendInput->setMinimumHeight(96);sendInput->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);sendInput->setFont(design::font(13,true));sendInput->setPlaceholderText(QStringLiteral("输入待发送数据 · 支持多行编辑"));editorLayout->addWidget(sendInput,1);
    validation=label(QStringLiteral("0 字节"),"sendValidation");validation->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);validation->setMinimumHeight(22);validation->setToolTip(QStringLiteral("Ctrl+Enter发送 / 停止；本地写出不等于对端确认"));editorLayout->addWidget(validation);body->addWidget(sendFields,1);
    auto* settingsPanel=named(new QWidget,"sendSettings");auto* settingsLayout=new QHBoxLayout(settingsPanel);settingsLayout->setContentsMargins(0,0,0,0);settingsLayout->setSpacing(12);
    auto* formats=rowLayout();formats->setSpacing(8);sendFormat=combo({"HEX",QStringLiteral("文本")},"sendFormat");encoding=combo({"UTF-8","GBK","ASCII","Latin-1"},"sendEncoding");eol=eolCombo("sendEol");checksumCombo=makeChecksumCombo("sendChecksum");sendFormat->setAccessibleName(QStringLiteral("发送格式"));encoding->setAccessibleName(QStringLiteral("文本编码"));eol->setAccessibleName(QStringLiteral("附加换行"));checksumCombo->setAccessibleName(QStringLiteral("附加校验"));
    auto* formatColumn=new QVBoxLayout;formatColumn->setSpacing(3);auto* formatCaption=label(QStringLiteral("发送格式"));formatCaption->setProperty("small",true);formatColumn->addWidget(formatCaption);auto* choices=rowLayout();choices->setSpacing(4);choices->addWidget(sendFormat,1);choices->addWidget(encoding,1);formatColumn->addLayout(choices);formats->addLayout(formatColumn,1);
    auto* eolColumn=new QVBoxLayout;eolColumn->setSpacing(3);auto* eolCaption=label(QStringLiteral("附加换行"));eolCaption->setProperty("small",true);eolColumn->addWidget(eolCaption);eolColumn->addWidget(eol);formats->addLayout(eolColumn);
    auto* crcColumn=new QVBoxLayout;crcColumn->setSpacing(3);auto* crcCaption=label(QStringLiteral("附加校验"));crcCaption->setProperty("small",true);crcColumn->addWidget(crcCaption);crcColumn->addWidget(checksumCombo);formats->addLayout(crcColumn);
    settingsLayout->addLayout(formats,1);
    auto* sendRow=rowLayout();sendRow->setSpacing(6);periodicFields=new QWidget;auto* pf=rowLayout();pf->setSpacing(4);periodicFields->setLayout(pf);
    periodic=named(new QCheckBox(QStringLiteral("周期")),"periodicEnabled");periodic->setAccessibleName(QStringLiteral("有限或持续周期发送"));periodic->setToolTip(QStringLiteral("运行中锁定内容、格式、换行、间隔及次数"));pf->addWidget(periodic);
    interval=spin(1,86400000,1000,"periodicInterval");interval->setSuffix(" ms");interval->setFixedWidth(98);interval->setAccessibleName(QStringLiteral("周期发送间隔"));interval->setToolTip(QStringLiteral("1000 ms · 允许 1–86,400,000 ms"));QObject::connect(interval,&QSpinBox::valueChanged,q,[this](int value){interval->setToolTip(QStringLiteral("%1 ms · 允许 1–86,400,000 ms").arg(value));});pf->addWidget(interval);
    count=spin(0,1000000,10,"periodicCount");count->setSpecialValueText(QStringLiteral("持续"));count->setSuffix(QStringLiteral(" 次"));count->setFixedWidth(90);count->setAccessibleName(QStringLiteral("发送次数，0 为持续"));count->setToolTip(QStringLiteral("0：持续，直到停止、断线或启动其他方案；其他值：有限次数"));pf->addWidget(count);sendRow->addWidget(periodicFields);
    sendButton=button(QStringLiteral("发送"),"sendButton");sendButton->setProperty("primary",true);sendRow->addWidget(sendButton,1);settingsLayout->addLayout(sendRow);body->addWidget(settingsPanel);l->addLayout(body,1);
    auto* quickRow=rowLayout();auto* chipsCaption=label(QStringLiteral("快捷命令"));chipsCaption->setProperty("small",true);quickRow->addWidget(chipsCaption);quickChips=named(new QWidget,"quickCommandChips");quickChipLayout=rowLayout();quickChips->setLayout(quickChipLayout);quickRow->addWidget(quickChips,1);
    auto* overflow=named(new QToolButton,"quickCommandOverflow");overflow->setText(QStringLiteral("更多 / 历史"));overflow->setProperty("quickMenu",true);overflow->setPopupMode(QToolButton::InstantPopup);overflow->setAccessibleName(QStringLiteral("所有快捷命令与发送历史"));quickRow->addWidget(overflow);l->addLayout(quickRow);
    auto* quick=new QVBoxLayout;quick->setContentsMargins(10,10,10,10);auto* quickCaption=label(QStringLiteral("全部快捷命令（仅载入）"));quick->addWidget(quickCaption);quickBox=combo({},"quickCommands");quick->addWidget(quickBox);auto* loadQuick=button(QStringLiteral("载入"),"loadQuickCommand");quick->addWidget(loadQuick);auto* historyCaption=label(QStringLiteral("发送历史（仅载入）"));quick->addWidget(historyCaption);historyBox=combo({},"sendHistory");quick->addWidget(historyBox);auto* loadHistory=button(QStringLiteral("载入"),"loadHistory");quick->addWidget(loadHistory);
    auto* quickMenu=new QMenu(overflow);auto* quickAction=new QWidgetAction(quickMenu);quickAction->setDefaultWidget(panel(quick));quickMenu->addAction(quickAction);overflow->setMenu(quickMenu);QObject::connect(loadQuick,&QPushButton::clicked,quickMenu,&QMenu::close);QObject::connect(loadHistory,&QPushButton::clicked,quickMenu,&QMenu::close);
    for(auto* cb:{sendFormat,encoding,eol,checksumCombo}) { QObject::connect(cb,&QComboBox::currentIndexChanged,q,[this]{validateSend();}); }
    QObject::connect(sendInput,&QPlainTextEdit::textChanged,q,[this]{validateSend();});QObject::connect(sendButton,&QPushButton::clicked,q,[this]{send();});
    QObject::connect(loadQuick,&QPushButton::clicked,q,[this]{const int i=quickBox->currentIndex();if(i>=0&&i<commands.size())loadCommand(commands[i]);});
    QObject::connect(loadHistory,&QPushButton::clicked,q,[this]{const int i=historyBox->currentIndex();if(i>=0&&i<history.size())loadCommand(history[i]);});
    QObject::connect(disconnectClient,&QPushButton::clicked,q,[this]{const auto id=clientTarget->currentData().toULongLong();if(id)c->disconnectClient(id);});QObject::connect(broadcast,&QCheckBox::toggled,q,[this]{updateState();});QObject::connect(clientTarget,&QComboBox::currentIndexChanged,q,[this]{updateTargetState();});return w;
}

QWidget* MainWindow::Impl::buildCommands() {
    auto* w=named(new QWidget,"commandsPage");auto* l=new QVBoxLayout(w);l->setContentsMargins(25,22,25,22);l->setSpacing(16);auto* header=rowLayout();auto* heading=label(QStringLiteral("命令库"));heading->setProperty("pageTitle",true);header->addWidget(heading,1);
    auto* add=button(QStringLiteral("添加命令"),"addCommand");add->setProperty("primary",true);header->addWidget(add);
    auto* edit=button(QStringLiteral("编辑"),"editCommand");auto* remove=button(QStringLiteral("删除"),"removeCommand");auto* load=button(QStringLiteral("载入工作台"),"loadCommand");auto* imp=button(QStringLiteral("导入 JSON"),"importCommands");auto* exp=button(QStringLiteral("导出 JSON"),"exportCommands");
    auto* more=named(new QToolButton,"commandMoreMenu");more->setText(QStringLiteral("更多"));more->setPopupMode(QToolButton::InstantPopup);auto* menu=new QMenu(more);more->setMenu(menu);header->addWidget(more);l->addLayout(header);
    for(auto* b:{edit,remove,load,imp,exp}){b->setParent(w);b->hide();auto* a=menu->addAction(b->text());QObject::connect(a,&QAction::triggered,b,&QPushButton::click);}
    auto* note=label(QStringLiteral("按分组管理常用发送数据，支持搜索、一键改组与载入工作台。"));note->setProperty("muted",true);l->addWidget(note);
    auto* filterRow=rowLayout();
    filterRow->addWidget(label(QStringLiteral("分组")));
    commandGroupFilter=combo({QStringLiteral("全部分组")},"commandGroupFilter");commandGroupFilter->setMinimumWidth(160);filterRow->addWidget(commandGroupFilter);
    renameCommandGroupButton=button(QStringLiteral("重命名分组"),"renameCommandGroup");renameCommandGroupButton->setEnabled(false);renameCommandGroupButton->setToolTip(QStringLiteral("选中具体分组后可批量重命名该组下所有命令"));filterRow->addWidget(renameCommandGroupButton);
    commandSearchInput=named(new QLineEdit,"commandSearchInput");commandSearchInput->setPlaceholderText(QStringLiteral("搜索命令名称、分组或报文内容…"));commandSearchInput->setClearButtonEnabled(true);filterRow->addWidget(commandSearchInput,1);
    l->addLayout(filterRow);
    commandList=named(new design::LibraryList(design::Icon::Terminal,QStringLiteral("尚未保存快捷命令"),QStringLiteral("添加常用数据，检查后载入工作台")),"commandList");commandList->setItemDelegate(new design::LibraryDelegate(design::Icon::Terminal,commandList));commandList->setAccessibleName(QStringLiteral("保存的命令库"));l->addWidget(commandList,1);
    QObject::connect(commandGroupFilter,&QComboBox::currentIndexChanged,q,[this]{selectedCommandGroup=commandGroupFilter->currentData().toString();refreshCommands();});
    QObject::connect(commandSearchInput,&QLineEdit::textChanged,q,[this]{refreshCommands();});
    QObject::connect(renameCommandGroupButton,&QPushButton::clicked,q,[this]{
        if(selectedCommandGroup.isEmpty()||selectedCommandGroup==QStringLiteral("__ungrouped__"))return;
        bool ok=false;
        const QString next=QInputDialog::getText(q,QStringLiteral("重命名分组"),QStringLiteral("将分组「%1」重命名为：").arg(selectedCommandGroup),QLineEdit::Normal,selectedCommandGroup,&ok).trimmed();
        if(!ok||next.isEmpty()||next==selectedCommandGroup)return;
        for(auto& cmd:commands)if(cmd.group.trimmed()==selectedCommandGroup)cmd.group=next;
        if(selectedQuickGroup==selectedCommandGroup)selectedQuickGroup=next;
        selectedCommandGroup=next;
        refreshCommands();persistCommands();
    });
    QObject::connect(add,&QPushButton::clicked,q,[this]{editCommand(true);});QObject::connect(edit,&QPushButton::clicked,q,[this]{editCommand(false);});QObject::connect(remove,&QPushButton::clicked,q,[this]{const int i=selectedCommandIndex();if(i>=0&&i<commands.size()){commands.removeAt(i);refreshCommands();persistCommands();}});
    QObject::connect(load,&QPushButton::clicked,q,[this]{const int i=selectedCommandIndex();if(i>=0&&i<commands.size()){loadCommand(commands[i]);navigate(0);}});
    QObject::connect(imp,&QPushButton::clicked,q,[this]{const auto path=QFileDialog::getOpenFileName(q,QStringLiteral("导入版本化命令"),{},"JSON (*.json)");if(path.isEmpty())return;QVector<Command> imported;QString error;if(!importCommands(path,&imported,&error)){showError(error);return;}commands=imported;refreshCommands();persistCommands();});
    QObject::connect(exp,&QPushButton::clicked,q,[this]{const auto path=QFileDialog::getSaveFileName(q,QStringLiteral("导出版本化命令"),"commands.json","JSON (*.json)");if(path.isEmpty())return;QString error;if(!exportCommands(path,commands,&error))showError(error);});return w;
}
QWidget* MainWindow::Impl::buildCaptures() {
    auto* w=named(new QWidget,"capturesPage");auto* l=new QVBoxLayout(w);l->setContentsMargins(25,22,25,22);l->setSpacing(16);auto* header=rowLayout();auto* heading=label(QStringLiteral("采集文件"));heading->setProperty("pageTitle",true);header->addWidget(heading,1);auto* back=button(QStringLiteral("返回工作台"),"captureReturn");header->addWidget(back);QObject::connect(back,&QPushButton::clicked,q,[this]{navigate(0);});l->addLayout(header);
    auto* note=label(QStringLiteral("记录真实通信字节、来源和方向。完整收尾后可导出为 JSON 或文本。"));note->setToolTip(QStringLiteral("最近实际目录索引最多1024条，包含活动采集；历史磁盘文件不会因索引上限删除，较早文件可显式选择导出。"));note->setProperty("muted",true);note->setWordWrap(true);l->addWidget(note);
    auto* refresh=button(QStringLiteral("刷新"),"refreshCaptures");refresh->setProperty("textAction",true);header->insertWidget(1,refresh);
    auto* replayBtn=button(QStringLiteral("在工作台回放"),"replayCaptureButton");replayBtn->setToolTip(QStringLiteral("使用当前协议解析规则与波形引擎顺序回放选中的 .pbc 采集文件"));header->insertWidget(2,replayBtn);
    auto* exp=button(QStringLiteral("导出选中实际采集"),"exportCapture");auto* open=button(QStringLiteral("选择实际采集文件导出…"),"openCapture");auto* more=named(new QToolButton,"captureMoreMenu");more->setText(QStringLiteral("更多"));more->setPopupMode(QToolButton::InstantPopup);auto* captureMenu=new QMenu(more);more->setMenu(captureMenu);header->insertWidget(3,more);for(auto* b:{exp,open}){b->setParent(w);b->hide();auto* action=captureMenu->addAction(b->text());QObject::connect(action,&QAction::triggered,b,&QPushButton::click);}
    exportCaptureButton=exp;openCaptureButton=open;
    auto* progressRow=rowLayout();exportStatus=label(QStringLiteral("没有导出任务"),"captureExportStatus");exportStatus->hide();progressRow->addWidget(exportStatus,1);cancelExport=button(QStringLiteral("取消导出"),"cancelCaptureExport");cancelExport->setEnabled(false);cancelExport->hide();progressRow->addWidget(cancelExport);l->addLayout(progressRow);
    exportProgress=named(new QProgressBar,"captureExportProgress");exportProgress->setRange(0,1000);exportProgress->setValue(0);exportProgress->setTextVisible(false);exportProgress->setFixedHeight(4);exportProgress->hide();l->addWidget(exportProgress);
    captureList=named(new design::LibraryList(design::Icon::Folder,QStringLiteral("暂无采集文件"),QStringLiteral("连接设备并开始记录后，实际文件会显示在这里")),"captureList");captureList->setItemDelegate(new design::LibraryDelegate(design::Icon::Folder,captureList));captureList->setAccessibleName(QStringLiteral("最近真实采集文件"));l->addWidget(captureList,1);
    QObject::connect(cancelExport,&QPushButton::clicked,q,[this]{if(exportJob){exportJob->cancel.store(true,std::memory_order_relaxed);exportStatus->setText(QStringLiteral("正在取消导出；原输出文件会保留。"));cancelExport->setEnabled(false);}});
    auto exportFile=[this](const QString& input){if(input.isEmpty())return;const auto output=QFileDialog::getSaveFileName(q,QStringLiteral("导出实际采集"),QFileInfo(input).completeBaseName()+".json","JSON (*.json);;Text (*.txt)");if(output.isEmpty())return;beginCaptureExport(input,output);};
    QObject::connect(refresh,&QPushButton::clicked,q,[this]{refreshCaptures(true);});
    QObject::connect(replayBtn,&QPushButton::clicked,q,[this]{if(auto* item=captureList->currentItem())replayCaptureInWorkbench(item->data(Qt::UserRole).toString());});
    QObject::connect(exp,&QPushButton::clicked,q,[this,exportFile]{auto* item=captureList->currentItem();if(item)exportFile(item->data(Qt::UserRole).toString());});QObject::connect(open,&QPushButton::clicked,q,[this,exportFile]{exportFile(QFileDialog::getOpenFileName(q,QStringLiteral("选择实际原始采集文件"),recordDirectory->text(),"Capture files (*.pbc *.bin);;All files (*)"));});return w;
}

QString MainWindow::Impl::selectedSerialPortName() const {
    if (!serialPort) return {};
    const int idx = serialPort->currentIndex();
    const QString text = serialPort->currentText().trimmed();
    if (idx >= 0 && serialPort->itemText(idx).trimmed() == text) {
        const QString real = serialPort->itemData(idx, Qt::UserRole).toString().trimmed();
        if (!real.isEmpty()) return real;
    }
    return text.section(QStringLiteral("·"), 0, 0).trimmed();
}

void MainWindow::Impl::enumerate() {
    const QString selected=selectedSerialPortName();const QSignalBlocker block(serialPort);serialPort->clear();
    for(const auto& p:QSerialPortInfo::availablePorts()){
        const QString desc=p.description().trimmed();
        const QString friendly=desc.isEmpty()?p.portName():QStringLiteral("%1 · %2").arg(p.portName(),desc);
        serialPort->addItem(friendly, p.portName());
        const int idx = serialPort->count() - 1;
        serialPort->setItemData(idx, desc, Qt::UserRole + 1);
        serialPort->setItemData(idx, desc + " · " + p.manufacturer() + " · " + p.systemLocation(), Qt::ToolTipRole);
    }
    const int matchedIdx=selected.isEmpty()?-1:serialPort->findData(selected, Qt::UserRole);
    if(matchedIdx>=0)serialPort->setCurrentIndex(matchedIdx);
    else serialPort->setCurrentText(selected);
    const QString address=localAddress->currentText();const QSignalBlocker blockAddress(localAddress);localAddress->clear();localAddress->addItem("127.0.0.1");localAddress->addItem("0.0.0.0");
    for(const auto& nic:QNetworkInterface::allInterfaces())for(const auto& e:nic.addressEntries())if(e.ip().protocol()==QAbstractSocket::IPv4Protocol){const auto ip=e.ip().toString();if(localAddress->findText(ip)<0){localAddress->addItem(ip);localAddress->setItemData(localAddress->count()-1,nic.humanReadableName(),Qt::ToolTipRole);}}
    localAddress->setCurrentText(address.isEmpty()?QStringLiteral("127.0.0.1"):address);
}
void MainWindow::Impl::applyTheme() {
    const auto theme=design::soft::colors(dark);
    const QString surface=theme.surface.name(),input=theme.well.name(),raised=theme.raised.name(),text=theme.ink.name(),muted=theme.muted.name(),dim=theme.disabled.name(),accent=theme.accent.name(),selection=theme.selection.name();
    QPalette pal;pal.setColor(QPalette::Window,QColor(surface));pal.setColor(QPalette::WindowText,QColor(text));pal.setColor(QPalette::Base,QColor(input));pal.setColor(QPalette::AlternateBase,QColor(surface));pal.setColor(QPalette::Text,QColor(text));pal.setColor(QPalette::Button,QColor(raised));pal.setColor(QPalette::ButtonText,QColor(text));pal.setColor(QPalette::Highlight,QColor(selection));pal.setColor(QPalette::HighlightedText,QColor(text));pal.setColor(QPalette::ToolTipBase,QColor(raised));pal.setColor(QPalette::ToolTipText,QColor(text));pal.setColor(QPalette::Disabled,QPalette::Text,QColor(dim));pal.setColor(QPalette::Disabled,QPalette::ButtonText,QColor(dim));q->setPalette(design::textPalette(pal,dark));q->setFont(design::font(13));q->setProperty("darkTheme",dark);
    q->setStyleSheet(ui::buildMainWindowStylesheet(dark,assets));
    design::soft::enable(q,dark);
    auto softPalette=design::soft::palette(q->palette(),dark);const auto softColors=design::soft::colors(dark);
    softPalette.setColor(QPalette::Window,softColors.surface);softPalette.setColor(QPalette::Base,softColors.well);
    softPalette.setColor(QPalette::Button,softColors.raised);softPalette.setColor(QPalette::AlternateBase,softColors.surface);
    softPalette.setColor(QPalette::Highlight,softColors.selection);q->setPalette(softPalette);
    title->setFont(design::font(18,false,true));q->findChild<QLabel*>("brandLabel")->setFont(design::font(16,false,true));eyebrow->setFont(design::font(11,true));endpoint->setFont(design::font(12,true));lossMetric->setFont(design::font(17));recordMetric->setFont(design::font(17));
    q->findChild<QLabel*>("brandMark")->setPixmap(design::icon(design::Icon::Brand,QColor(accent),26).pixmap(26,26));q->findChild<QLabel*>("interfaceIcon")->setPixmap(design::icon(design::Icon::Network,QColor(muted),16).pixmap(16,16));q->findChild<QLabel*>("composerIcon")->setPixmap(design::icon(design::Icon::Terminal,QColor(muted),14).pixmap(14,14));
    const QPair<const char*,design::Icon> icons[]={{"addProfile",design::Icon::Plus},{"editProfile",design::Icon::Edit},{"removeProfile",design::Icon::Trash},{"saveProfiles",design::Icon::Save},{"importProfiles",design::Icon::Import},{"exportProfiles",design::Icon::Export},{"clearDisplay",design::Icon::Trash},{"resetStatistics",design::Icon::Reset},{"copyRecord",design::Icon::Copy},{"copyInspectorBytes",design::Icon::Copy}};
    for(const auto& entry:icons){auto* b=q->findChild<QPushButton*>(entry.first);if(!b->text().isEmpty())b->setToolTip(b->text());b->setText({});b->setIcon(design::icon(entry.second,QColor(muted),16));}
    themeButton->setToolTip(dark?QStringLiteral("切换浅色主题"):QStringLiteral("切换深色主题"));themeButton->setAccessibleName(themeButton->toolTip());themeButton->setText({});themeButton->setIcon(design::icon(dark?design::Icon::Sun:design::Icon::Moon,QColor(muted)));
    auto* profileMore=q->findChild<QToolButton*>("profileMoreMenu");profileMore->setText({});profileMore->setIcon(design::icon(design::Icon::More,QColor(muted),18));
    q->findChild<QToolButton*>("operationsMenu")->setIcon(design::icon(design::Icon::Menu,QColor(muted)));
    q->findChild<QToolButton*>("advancedSettings")->setIcon(design::icon(q->findChild<QToolButton*>("advancedSettings")->isChecked()?design::Icon::Down:design::Icon::Right,QColor(muted),12));
    sendButton->setIcon(design::icon(c->periodicActive()?design::Icon::Stop:design::Icon::Send,theme.accentInk,14));recordButton->setIcon(design::icon(c->recording()?design::Icon::Stop:design::Icon::Record,theme.accentInk,14));connectButton->setIcon(design::icon(design::Icon::Plug,theme.accentInk,15));
    for(int i=0;i<4;++i)railNavigation[i]->setIcon(design::icon(i==0?design::Icon::Workspace:i==1?design::Icon::Folder:i==2?design::Icon::Terminal:design::Icon::Workflow,QColor(railNavigation[i]->isChecked()?accent:muted),20));
    profilesPopup->setProperty("darkTheme",dark);profilesPopup->setPalette(q->palette());profilePicker->update();
    if(httpPage)httpPage->setDarkTheme(dark);
    if(webSocketPage)webSocketPage->setDarkTheme(dark);
    if(bridgePage)bridgePage->setDarkTheme(dark);
    if(workflowPage)workflowPage->setDarkTheme(dark);
    if(waveformPlot)waveformPlot->setDarkTheme(dark);
    refreshDensity();
    q->layout()->activate();
    scheduleWorkspaceReflow();
    trend->theme(dark);profileList->viewport()->update();table->viewport()->update();recolorText();inspect();settings.setValue("ui/dark",dark);
}
void MainWindow::Impl::applyConfig(const ConnectionConfig& cfg) {
    loading=true;localAddress->setCurrentText(fromStd(cfg.localAddress));localPort->setValue(cfg.localPort);remoteAddress->setText(fromStd(cfg.remoteAddress));remotePort->setValue(cfg.remotePort);
    const QString realPort=fromStd(cfg.serialPort);
    const int portIdx=realPort.isEmpty()?-1:serialPort->findData(realPort,Qt::UserRole);
    if(portIdx>=0)serialPort->setCurrentIndex(portIdx);
    else serialPort->setCurrentText(realPort);
    baud->setCurrentText(QString::number(cfg.baudRate));dataBits->setCurrentText(QString::number(cfg.dataBits));parity->setCurrentText(fromStd(cfg.parity));stopBits->setCurrentText(fromStd(cfg.stopBits));flow->setCurrentText(fromStd(cfg.flowControl));
    selectData(framingMode,cfg.framingMode.empty()?QStringLiteral("none"):fromStd(cfg.framingMode));framingTimeout->setValue(cfg.framingTimeoutMs);framingDelimiter->setText(fromStd(cfg.framingDelimiter));
    dtrCheck->setChecked(cfg.dtr);rtsCheck->setChecked(cfg.rts);udpBroadcastCheck->setChecked(cfg.udpBroadcast);
    if(multicastGroupEdit)multicastGroupEdit->setText(fromStd(cfg.multicastGroup));
    if(tcpKeepAliveCheck)tcpKeepAliveCheck->setChecked(cfg.tcpKeepAlive);
    if(autoReconnectCheck)autoReconnectCheck->setChecked(cfg.autoReconnect);
    if(reconnectIntervalSpin)reconnectIntervalSpin->setValue(cfg.reconnectIntervalMs);
    timeout->setValue(cfg.connectTimeoutMs);rxBuffer->setValue(int(cfg.receiveBufferBytes));txBuffer->setValue(int(cfg.sendBufferBytes));sendQueue->setValue(int(cfg.sendQueueBytes));sequence->setChecked(cfg.sequenceAnalysis);seqOffset->setValue(int(cfg.sequenceOffset));seqBigEndian->setChecked(cfg.sequenceBigEndian);seqWindow->setValue(int(cfg.sequenceWindow));loading=false;title->setText(fromStd(cfg.name));connectionError->clear();updateState();
}
bool MainWindow::Impl::readConfig(ConnectionConfig* cfg,QString* error) const {
    *cfg=profiles[profileIndex];cfg->localAddress=toStd(localAddress->currentText().trimmed());cfg->localPort=std::uint16_t(localPort->value());cfg->remoteAddress=toStd(remoteAddress->text().trimmed());cfg->remotePort=std::uint16_t(remotePort->value());cfg->serialPort=toStd(selectedSerialPortName());
    bool validBaud=false;cfg->baudRate=baud->currentText().toInt(&validBaud);cfg->dataBits=dataBits->currentText().toInt();cfg->parity=toStd(parity->currentText());cfg->stopBits=toStd(stopBits->currentText());cfg->flowControl=toStd(flow->currentText());cfg->connectTimeoutMs=timeout->value();cfg->receiveBufferBytes=std::size_t(rxBuffer->value());cfg->sendBufferBytes=std::size_t(txBuffer->value());cfg->sendQueueBytes=std::size_t(sendQueue->value());cfg->sequenceAnalysis=sequence->isChecked();cfg->sequenceOffset=std::size_t(seqOffset->value());cfg->sequenceBigEndian=seqBigEndian->isChecked();cfg->sequenceWindow=std::size_t(seqWindow->value());
    cfg->sequenceAnalysis = cfg->kind == TransportKind::Udp && sequence->isChecked();
    cfg->framingMode = cfg->kind == TransportKind::Udp ? "none" : toStd(framingMode->currentData().toString());
    cfg->framingTimeoutMs = framingTimeout->value();
    cfg->framingDelimiter = toStd(framingDelimiter->text().trimmed());
    cfg->dtr = cfg->kind == TransportKind::Serial && dtrCheck->isChecked();
    cfg->rts = cfg->kind == TransportKind::Serial && rtsCheck->isChecked();
    cfg->udpBroadcast = cfg->kind == TransportKind::Udp && udpBroadcastCheck->isChecked();
    cfg->multicastGroup = (cfg->kind == TransportKind::Udp && multicastGroupEdit) ? toStd(multicastGroupEdit->text().trimmed()) : std::string();
    const bool isTcp = (cfg->kind == TransportKind::TcpClient || cfg->kind == TransportKind::TcpServer);
    cfg->tcpKeepAlive = isTcp && tcpKeepAliveCheck && tcpKeepAliveCheck->isChecked();
    cfg->autoReconnect = (cfg->kind == TransportKind::TcpClient) && autoReconnectCheck && autoReconnectCheck->isChecked();
    cfg->reconnectIntervalMs = reconnectIntervalSpin ? reconnectIntervalSpin->value() : 3000;
    if(!cfg->multicastGroup.empty()){const QHostAddress mcast(multicastGroupEdit->text().trimmed());if(mcast.protocol()!=QAbstractSocket::IPv4Protocol||!mcast.isMulticast()){*error=QStringLiteral("UDP 组播地址需为有效 IPv4 组播段（224.0.0.0–239.255.255.255）。");return false;}}
    if(cfg->framingMode=="delimiter"){QString delimErr;const auto delim=encodePayload(framingDelimiter->text(),true,QStringLiteral("UTF-8"),QStringLiteral("none"),&delimErr);if(!delimErr.isEmpty()||delim.isEmpty()||delim.size()>64){*error=QStringLiteral("分隔符帧尾需填写 1–64 字节有效 HEX，例如 0D 0A。");return false;}}
    if(cfg->kind==TransportKind::Serial){if(cfg->serialPort.empty()){*error=QStringLiteral("请输入或选择真实串口设备。");return false;}if(!validBaud||cfg->baudRate<=0||cfg->baudRate>4000000){*error=QStringLiteral("波特率必须是 1–4,000,000 范围内的整数。");return false;}}
    else {const QHostAddress local(localAddress->currentText().trimmed());if(local.protocol()!=QAbstractSocket::IPv4Protocol){*error=QStringLiteral("本地绑定地址必须是有效 IPv4 地址。");return false;}if((cfg->kind==TransportKind::TcpClient||cfg->kind==TransportKind::Udp)&&(cfg->remoteAddress.empty()||remoteAddress->text().contains(QChar(' ')))){*error=QStringLiteral("请填写有效目标 IP 或域名。");return false;}}
    if((cfg->kind==TransportKind::TcpClient||cfg->kind==TransportKind::Udp)&&!cfg->remotePort){*error=QStringLiteral("目标端口必须是 1–65,535；0 仅可保留在串口/服务端方案的非活动目标字段。");return false;}
    return true;
}
void MainWindow::Impl::refreshProfiles() {
    const QSignalBlocker block(profileList);if(profileList->count()!=profiles.size())profileList->clear();
    for(int i=0;i<profiles.size();++i){const auto& p=profiles[i];const QString detail=p.kind==TransportKind::Serial?QStringLiteral("%1 · %2 baud").arg(p.serialPort.empty()?QStringLiteral("端口未选择"):fromStd(p.serialPort)).arg(p.baudRate):transportText(p.kind)+QStringLiteral(" · ")+endpointText({p.kind==TransportKind::TcpClient?p.remoteAddress:p.localAddress,p.kind==TransportKind::TcpClient?p.remotePort:p.localPort});auto* item=i<profileList->count()?profileList->item(i):new QListWidgetItem(profileList);item->setText(fromStd(p.name)+'\n'+detail);item->setData(Qt::UserRole,int(p.kind));item->setToolTip(fromStd(p.name)+'\n'+detail+(p.kind==TransportKind::Udp?QStringLiteral("\n发送目标 ")+endpointText({p.remoteAddress,p.remotePort}):QString()));}
    profileCount->setText(QString::number(profiles.size()));profileCount->setToolTip(QStringLiteral("已保存 %1 个方案；点击当前方案搜索和切换。").arg(profiles.size()));profileList->setCurrentRow(std::clamp(profileIndex,0,int(profiles.size())-1));filterProfiles();updateProfilePicker();
}
void MainWindow::Impl::restoreParked() {
    if(!parkedController)return;
    c->stop();c=parkedController;parkedController=nullptr;parkedProfile=-1;
    auto* discarded=model;model=parkedModel;parkedModel=nullptr;proxy->setSourceModel(model);delete discarded;
    streamView->clear();QTextCursor cursor(streamView->document());cursor.insertFragment(QTextDocumentFragment(parkedDocument));delete parkedDocument;parkedDocument=nullptr;
    lastDisplaySequence=parkedOrdinal;streamOmittedCharacters=parkedOmitted;
    sendFormat->setCurrentIndex(parkedComposer.hex?0:1);encoding->setCurrentText(parkedComposer.encoding);selectEol(eol,parkedComposer.eol);selectData(checksumCombo,parkedComposer.checksum);sendInput->setPlainText(parkedComposer.input);periodic->setChecked(parkedComposer.periodic);interval->setValue(parkedComposer.intervalMs);count->setValue(parkedComposer.count);
    recordDirectory->setText(parkedRecordDirectory);rotation->setValue(parkedRotation);duration->setValue(parkedDuration);recordQueue->setValue(parkedRecordQueue);
    banner->setText(parkedError);banner->setVisible(!parkedError.isEmpty());model->setText(displayFormat->currentIndex()==1);model->setTextEncoding(receiveEncoding->currentText());model->setPureStream(pureStream->isChecked());if(parkedTextFormat!=textFormat->currentIndex())renderTextPreview();recolorText();
}
void MainWindow::Impl::activateProfile(int index,bool preserve) {
    if(index<0||index>=profiles.size())return;
    if(preserve&&index==profileIndex&&(c->connected()||c->connecting()))return;
    if(preserve&&parkedController&&index==parkedProfile){
        restoreParked();profileIndex=index;trend->clear();refreshProfiles();applyConfig(profiles[index]);inspect();snapshot();settings.setValue("ui/profile",index);return;
    }
    if(preserve&&!parkedController&&(c->connected()||c->connecting())){
        parkedController=c;parkedProfile=profileIndex;parkedModel=model;parkedDocument=streamView->document()->clone(this);parkedOrdinal=lastDisplaySequence;parkedOmitted=streamOmittedCharacters;parkedTextFormat=textFormat->currentIndex();parkedError=banner->isVisible()?banner->text():QString();
        parkedComposer.input=sendInput->toPlainText();parkedComposer.hex=sendFormat->currentIndex()==0;parkedComposer.encoding=encoding->currentText();parkedComposer.eol=eol->currentData().toString();parkedComposer.checksum=checksumCombo->currentData().toString();parkedComposer.periodic=periodic->isChecked();parkedComposer.intervalMs=interval->value();parkedComposer.count=count->value();
        parkedRecordDirectory=recordDirectory->text();parkedRotation=rotation->value();parkedDuration=duration->value();parkedRecordQueue=recordQueue->value();
        if(!browseController){browseController=new SessionController(this);connectController(browseController);}
        c=browseController;model=new RecordModel(q);bindModelSignals(model);model->setText(displayFormat->currentIndex()==1);model->setTextEncoding(receiveEncoding->currentText());model->setPureStream(pureStream->isChecked());model->setStreamFormat(textFormat->currentIndex());proxy->setSourceModel(model);
    }else if(!preserve&&parkedController)restoreParked();
    profileIndex=index;
    c->selectConfiguration(profiles[index]);
    model->clear();streamView->clear();lastDisplaySequence=0;streamOmittedCharacters=0;
    trend->clear();ticks=0;banner->clear();banner->hide();connectionError->clear();q->statusBar()->clearMessage();
    refreshProfiles();applyConfig(profiles[index]);inspect();snapshot();settings.setValue("ui/profile",index);
}
void MainWindow::Impl::selectProfile(int index) {
    if(index<0||index>=profiles.size()||loading)return;
    ConnectionConfig cfg;QString error;if(profileIndex>=0&&profileIndex<profiles.size()&&readConfig(&cfg,&error))profiles[profileIndex]=cfg;
    activateProfile(index,true);
}
void MainWindow::Impl::editProfile(bool add) {
    if(!add&&protectWorkflowProfiles())return;
    const auto* httpStore=httpPage->projectStore();
    const auto httpContext=QStringLiteral("保存到项目：%1\n当前环境：%2（仅提供发送时的地址和变量）").arg(httpStore->project().value("name").toString(),httpStore->environment().value("name").toString());
    design::ConnectionDialog dialog(q,add,add?(workspaceMode==1?4:workspaceMode==2?5:3):int(profiles[profileIndex].kind),add?QString():fromStd(profiles[profileIndex].name),dark,httpContext);
    auto* name=dialog.name;auto* kind=dialog.kind;
    QObject::connect(dialog.buttons,&QDialogButtonBox::accepted,&dialog,[&]{
        if(name->text().trimmed().isEmpty()){dialog.showError(kind->currentIndex()==4?QStringLiteral("请填写请求名称，例如用户登录。"):kind->currentIndex()==5?QStringLiteral("请填写连接名称。"):QStringLiteral("请填写方案名称。"));name->setFocus();return;}
        if(kind->currentIndex()>=4){
            auto* page=kind->currentIndex()==4?httpPage:webSocketPage;QString error;
            if(!page->createSavedRequest(name->text(),kind->currentIndex()==4?QString():dialog.url->text(),&error)){dialog.showError(error);return;}
        }
        dialog.accept();
    });
    if(dialog.exec()!=QDialog::Accepted)return;
    if(kind->currentIndex()>=4){workspaceModeButtons[kind->currentIndex()==4?1:2]->click();(kind->currentIndex()==4?httpPage:webSocketPage)->focusUrl();return;}
    // Read before creating another profile: valid unsaved edits belong to the old profile.
    ConnectionConfig prior;QString priorError;if(readConfig(&prior,&priorError))profiles[profileIndex]=prior;
    ConnectionConfig cfg=add?ConnectionConfig():profiles[profileIndex];
    const auto newKind=TransportKind(kind->currentIndex());
    if(add){cfg.localAddress=newKind==TransportKind::TcpClient?"0.0.0.0":"127.0.0.1";if(newKind==TransportKind::TcpClient){cfg.localPort=0;cfg.remotePort=9000;}}
    else if(cfg.kind!=newKind&&newKind==TransportKind::TcpClient){cfg.localAddress="0.0.0.0";cfg.localPort=0;}
    cfg.name=toStd(name->text().trimmed());cfg.kind=newKind;if(cfg.kind!=TransportKind::Udp)cfg.sequenceAnalysis=false;
    const int selected=add?int(profiles.size()):profileIndex;if(add)profiles.push_back(cfg);else profiles[selected]=cfg;
    activateProfile(selected,add||parkedController!=nullptr);persistProfiles();if(add)workspaceModeButtons[0]->click();
}
void MainWindow::Impl::persistProfiles() {QString error;if(!saveProfiles(profiles,&error))showError(error);else q->statusBar()->showMessage(QStringLiteral("连接方案已保存；下次启动不会自动连接。"),5000);}
int MainWindow::Impl::selectedCommandIndex() const {
    if(!commandList)return -1;
    if(auto* item=commandList->currentItem()){
        const QVariant v=item->data(Qt::UserRole);
        if(v.isValid()){
            const int idx=v.toInt();
            if(idx>=0&&idx<commands.size())return idx;
        }
    }
    const int row=commandList->currentRow();
    return (row>=0&&row<commands.size())?row:-1;
}
void MainWindow::Impl::refreshCommands() {
    auto safeClearList=[](QListWidget* list){
        if(!list)return;
        for(int r=0;r<list->count();++r){
            if(auto* item=list->item(r)){
                if(auto* w=list->itemWidget(item)){
                    list->removeItemWidget(item);
                    w->hide();
                    w->setParent(nullptr);
                    w->deleteLater();
                }
            }
        }
        list->clear();
    };
    const int prevCmdIdx=selectedCommandIndex();
    safeClearList(commandList);quickBox->clear();
    safeClearList(quickDrawerList);
    while(auto* item=quickChipLayout->takeAt(0)){delete item->widget();delete item;}

    // Collect distinct groups in first-seen order and their command counts
    QStringList groupOrder;
    QMap<QString,int> groupCounts;
    int ungroupedCount=0;
    for(const auto& cmd:commands){
        const QString g=cmd.group.trimmed();
        if(g.isEmpty()){++ungroupedCount;}
        else{
            if(!groupCounts.contains(g))groupOrder.push_back(g);
            groupCounts[g]+=1;
        }
    }
    const bool hasAnyGroup=!groupOrder.isEmpty();

    auto syncGroupCombo=[&](QComboBox* box,QString& currentKey){
        if(!box)return;
        const QSignalBlocker block(box);
        box->clear();
        box->addItem(QStringLiteral("全部分组 (%1)").arg(commands.size()),QString());
        for(const auto& g:groupOrder)box->addItem(QStringLiteral("%1 (%2)").arg(g).arg(groupCounts.value(g)),g);
        if(ungroupedCount>0&&hasAnyGroup)box->addItem(QStringLiteral("未分组 (%1)").arg(ungroupedCount),QStringLiteral("__ungrouped__"));
        const int idx=box->findData(currentKey);
        if(idx>=0)box->setCurrentIndex(idx);
        else{currentKey.clear();box->setCurrentIndex(0);}
    };
    syncGroupCombo(commandGroupFilter,selectedCommandGroup);
    syncGroupCombo(quickGroupFilter,selectedQuickGroup);
    if(renameCommandGroupButton)renameCommandGroupButton->setEnabled(!selectedCommandGroup.isEmpty()&&selectedCommandGroup!=QStringLiteral("__ungrouped__"));

    const QString searchQuery=commandSearchInput?commandSearchInput->text().trimmed():QString();
    int restoreRow=-1;

    for(int i=0;i<commands.size();++i){
        const auto cmd=commands[i];
        quickBox->addItem(cmd.name);
        if(i<3){auto* chip=button(cmd.name,("quickCommandChip"+QByteArray::number(i)).constData());chip->setText(chip->fontMetrics().elidedText(cmd.name,Qt::ElideRight,110));chip->setToolTip(cmd.name+QStringLiteral("；点击填入发送区"));chip->setProperty("quickChip",true);quickChipLayout->addWidget(chip);QObject::connect(chip,&QPushButton::clicked,q,[this,cmd]{loadCommand(cmd);});}

        const QString g=cmd.group.trimmed();
        const bool groupMatch=selectedCommandGroup.isEmpty()||(selectedCommandGroup==QStringLiteral("__ungrouped__")?g.isEmpty():g==selectedCommandGroup);
        const bool searchMatch=searchQuery.isEmpty()||cmd.name.contains(searchQuery,Qt::CaseInsensitive)||g.contains(searchQuery,Qt::CaseInsensitive)||cmd.input.contains(searchQuery,Qt::CaseInsensitive);
        if(!groupMatch||!searchMatch)continue;

        const auto schedule=cmd.periodic?QStringLiteral("周期 %1 ms · %2").arg(cmd.intervalMs).arg(cmd.count?QStringLiteral("%1 次").arg(cmd.count):QStringLiteral("持续")):QStringLiteral("连发延时 %1 ms").arg(cmd.batchDelayMs);
        const auto crcTag=checksumLabel(cmd.checksum);
        const auto detail=QStringLiteral("%1 · 换行 %2%3 · %4").arg(cmd.hex?QStringLiteral("HEX"):cmd.encoding,eolText(cmd.eol),crcTag.isEmpty()?QString():QStringLiteral(" · ")+crcTag,schedule);
        auto* item=new QListWidgetItem(cmd.name+'\n'+detail+'\n'+cmd.input.left(160),commandList);
        item->setSizeHint({300,84});item->setData(Qt::UserRole,i);item->setData(Qt::UserRole+10,true);
        if(i==prevCmdIdx)restoreRow=commandList->count()-1;
        auto* row=new QWidget;auto* layout=new QHBoxLayout(row);layout->setContentsMargins(16,10,16,10);layout->setSpacing(12);
        auto* badge=label(cmd.hex?QStringLiteral("HEX"):QStringLiteral("TEXT"));badge->setFont(design::font(11,true));badge->setProperty("muted",true);badge->setFixedWidth(40);layout->addWidget(badge);
        auto* text=new QVBoxLayout;text->setSpacing(3);
        auto* titleRow=rowLayout();titleRow->setSpacing(6);
        auto* name=label(cmd.name);name->setFont(design::font(13,false,true));name->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);titleRow->addWidget(name);
        if(!g.isEmpty()){
            auto* gBadge=label(g,"commandGroupBadge");
            gBadge->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Fixed);
            titleRow->addWidget(gBadge);
        }
        titleRow->addStretch(1);
        text->addLayout(titleRow);
        auto* preview=label(cmd.input.left(100).replace('\n',' '));preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);preview->setFont(design::font(12,true));text->addWidget(preview);
        auto* meta=label(detail);meta->setProperty("small",true);meta->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);text->addWidget(meta);
        layout->addLayout(text,1);
        auto* load=button(QStringLiteral("载入"),("commandRowLoad"+QByteArray::number(i)).constData());auto* edit=button(QStringLiteral("编辑"),("commandRowEdit"+QByteArray::number(i)).constData());auto* exp=button(QStringLiteral("导出"),("commandRowExport"+QByteArray::number(i)).constData());auto* remove=button(QStringLiteral("删除"),("commandRowDelete"+QByteArray::number(i)).constData());for(auto* b:{load,edit,exp,remove}){b->setProperty("textAction",true);layout->addWidget(b);}
        QObject::connect(load,&QPushButton::clicked,q,[this,cmd]{loadCommand(cmd);navigate(0);});
        QObject::connect(edit,&QPushButton::clicked,q,[this,item]{commandList->setCurrentItem(item);editCommand(false);});
        QObject::connect(remove,&QPushButton::clicked,q,[this,i]{if(i>=0&&i<commands.size()){commands.removeAt(i);refreshCommands();persistCommands();}});
        QObject::connect(exp,&QPushButton::clicked,q,[this,cmd]{const auto output=QFileDialog::getSaveFileName(q,QStringLiteral("导出命令"),"command.json","JSON (*.json)");if(output.isEmpty())return;QString error;if(!exportCommands(output,{cmd},&error))showError(error);});
        commandList->setItemWidget(item,row);
    }

    // Build Quick Send drawer with real collapsible group sections when groups exist
    if(quickDrawerList){
        auto addQuickCmdRow=[&](int i,bool indented){
            const auto& cmd=commands[i];
            auto* dItem=new QListWidgetItem(quickDrawerList);dItem->setSizeHint({220,54});
            auto* dRow=new QWidget;auto* dLayout=new QHBoxLayout(dRow);
            dLayout->setContentsMargins(indented?14:6,5,6,5);dLayout->setSpacing(6);
            auto* dCheck=named(new QCheckBox,("quickDrawerCheck"+QByteArray::number(i)).constData());
            dCheck->setChecked(cmd.batchChecked);
            dCheck->setToolTip(QStringLiteral("勾选参与「▶ 连发勾选」顺序发送"));
            QObject::connect(dCheck,&QCheckBox::toggled,q,[this,i](bool on){
                if(i>=0&&i<commands.size()){commands[i].batchChecked=on;persistCommands();updateBatchControls();}
            });
            dLayout->addWidget(dCheck);
            auto* dInfo=new QVBoxLayout;dInfo->setSpacing(2);
            auto* dTitle=label(cmd.name);dTitle->setFont(design::font(12,false,true));dTitle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            auto* dSub=label(QStringLiteral("%1 · %2ms · %3").arg(cmd.hex?QStringLiteral("HEX"):cmd.encoding).arg(cmd.batchDelayMs).arg(cmd.input.left(40).replace('\n',' ')));dSub->setProperty("small",true);dSub->setProperty("muted",true);dSub->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            dInfo->addWidget(dTitle);dInfo->addWidget(dSub);dLayout->addLayout(dInfo,1);
            auto* dFill=button(QStringLiteral("填入"),("quickDrawerLoad"+QByteArray::number(i)).constData());dFill->setProperty("textAction",true);
            auto* dSend=button(QStringLiteral("发送"),("quickDrawerSend"+QByteArray::number(i)).constData());dSend->setProperty("primary",true);
            dLayout->addWidget(dFill);dLayout->addWidget(dSend);
            QObject::connect(dFill,&QPushButton::clicked,q,[this,cmd]{loadCommand(cmd);});
            QObject::connect(dSend,&QPushButton::clicked,q,[this,cmd]{sendCommandDirect(cmd);});
            quickDrawerList->setItemWidget(dItem,dRow);
        };

        if(hasAnyGroup&&selectedQuickGroup.isEmpty()){
            QStringList sections=groupOrder;
            if(ungroupedCount>0)sections.push_back(QStringLiteral("__ungrouped__"));
            for(int si=0;si<sections.size();++si){
                const QString key=sections[si];
                const bool isUngrouped=(key==QStringLiteral("__ungrouped__"));
                const QString displayName=isUngrouped?QStringLiteral("未分组"):key;
                QVector<int> memberIndices;
                int memberChecked=0;
                for(int i=0;i<commands.size();++i){
                    const QString g=commands[i].group.trimmed();
                    if(isUngrouped?g.isEmpty():(g==key)){
                        memberIndices.push_back(i);
                        if(commands[i].batchChecked)++memberChecked;
                    }
                }
                if(memberIndices.isEmpty())continue;
                const bool collapsed=collapsedQuickGroups.contains(key);
                auto* hItem=new QListWidgetItem(quickDrawerList);
                hItem->setSizeHint({220,34});
                hItem->setFlags(Qt::ItemIsEnabled);
                auto* hRow=named(new QWidget,"quickGroupHeader");
                auto* hl=new QHBoxLayout(hRow);hl->setContentsMargins(6,3,6,3);hl->setSpacing(4);
                auto* toggleBtn=button(QStringLiteral("%1  %2 (%3)").arg(collapsed?QStringLiteral("▸"):QStringLiteral("▾"),displayName).arg(memberIndices.size()),("quickGroupToggle"+QByteArray::number(si)).constData());
                toggleBtn->setProperty("groupToggle",true);
                toggleBtn->setToolTip(collapsed?QStringLiteral("点击展开该分组"):QStringLiteral("点击折叠该分组"));
                hl->addWidget(toggleBtn,1);
                const bool allChecked=(memberChecked==memberIndices.size());
                auto* selGrpBtn=button(allChecked?QStringLiteral("取消全选"):QStringLiteral("全选"),("quickGroupSelect"+QByteArray::number(si)).constData());
                selGrpBtn->setProperty("textAction",true);
                auto* runGrpBtn=button(QStringLiteral("▶ 连发"),("quickGroupRun"+QByteArray::number(si)).constData());
                runGrpBtn->setProperty("textAction",true);
                runGrpBtn->setToolTip(QStringLiteral("按序连发「%1」组内全部 %2 条指令").arg(displayName).arg(memberIndices.size()));
                hl->addWidget(selGrpBtn);hl->addWidget(runGrpBtn);
                QObject::connect(toggleBtn,&QPushButton::clicked,q,[this,key]{
                    if(collapsedQuickGroups.contains(key))collapsedQuickGroups.remove(key);
                    else collapsedQuickGroups.insert(key);
                    refreshCommands();
                });
                QObject::connect(selGrpBtn,&QPushButton::clicked,q,[this,key,isUngrouped,nextChecked=!allChecked]{
                    for(auto& cmd:commands){
                        const QString g=cmd.group.trimmed();
                        if(isUngrouped?g.isEmpty():(g==key))cmd.batchChecked=nextChecked;
                    }
                    refreshCommands();persistCommands();
                });
                QObject::connect(runGrpBtn,&QPushButton::clicked,q,[this,key]{startBatchGroupCommands(key);});
                quickDrawerList->setItemWidget(hItem,hRow);
                if(!collapsed){
                    for(int idx:memberIndices)addQuickCmdRow(idx,true);
                }
            }
        }else{
            for(int i=0;i<commands.size();++i){
                const QString g=commands[i].group.trimmed();
                const bool match=selectedQuickGroup.isEmpty()||(selectedQuickGroup==QStringLiteral("__ungrouped__")?g.isEmpty():g==selectedQuickGroup);
                if(match)addQuickCmdRow(i,false);
            }
        }
    }

    if(commands.isEmpty()){auto* empty=label(QStringLiteral("尚未保存命令"));empty->setProperty("small",true);quickChipLayout->addWidget(empty);}quickChipLayout->addStretch();
    if(commandList->count()>0)commandList->setCurrentRow(restoreRow>=0?restoreRow:0);
    updateBatchControls();
}
void MainWindow::Impl::editCommand(bool add) {
    const int i=selectedCommandIndex();if(!add&&(i<0||i>=commands.size()))return;Command cmd;if(!add)cmd=commands[i];
    if(add){
        if(!selectedCommandGroup.isEmpty()&&selectedCommandGroup!=QStringLiteral("__ungrouped__")&&pages&&pages->currentIndex()==2)
            cmd.group=selectedCommandGroup;
        else if(!selectedQuickGroup.isEmpty()&&selectedQuickGroup!=QStringLiteral("__ungrouped__"))
            cmd.group=selectedQuickGroup;
    }
    QDialog dialog(q);dialog.setObjectName("commandDialog");dialog.setWindowTitle(add?QStringLiteral("添加命令"):QStringLiteral("编辑命令"));dialog.resize(520,560);auto* l=new QVBoxLayout(&dialog);auto* f=new QFormLayout;f->setRowWrapPolicy(QFormLayout::WrapAllRows);f->setVerticalSpacing(7);
    auto* name=named(new QLineEdit(cmd.name),"commandName");name->setPlaceholderText(QStringLiteral("例如：读取设备状态"));
    auto* groupCombo=named(new QComboBox,"commandGroup");groupCombo->setEditable(true);
    if(auto* le=groupCombo->lineEdit())le->setPlaceholderText(QStringLiteral("可选分组，直接选择已有分组或输入新分组名"));
    QStringList existingGroups;
    for(const auto& cItem:commands){const QString g=cItem.group.trimmed();if(!g.isEmpty()&&!existingGroups.contains(g))existingGroups.push_back(g);}
    groupCombo->addItem(QString());
    groupCombo->addItems(existingGroups);
    groupCombo->setCurrentText(cmd.group);
    auto* format=combo({"HEX",QStringLiteral("文本")},"commandFormat");format->setCurrentIndex(cmd.hex?0:1);auto* enc=combo({"UTF-8","GBK","ASCII","Latin-1"},"commandEncoding");enc->setCurrentText(cmd.encoding);auto* end=eolCombo("commandEol");selectEol(end,cmd.eol);auto* crc=makeChecksumCombo("commandChecksum");selectData(crc,cmd.checksum);
    auto* batchDelaySpin=spin(0,600000,cmd.batchDelayMs,"commandBatchDelay");batchDelaySpin->setSuffix(" ms");batchDelaySpin->setToolTip(QStringLiteral("多条顺序连发时，发送完本条后的等待间隔"));
    buddy(f,QStringLiteral("名称"),name);buddy(f,QStringLiteral("分组（可选）"),groupCombo);buddy(f,QStringLiteral("格式"),format);buddy(f,QStringLiteral("编码"),enc);buddy(f,QStringLiteral("附加换行"),end);buddy(f,QStringLiteral("附加校验"),crc);buddy(f,QStringLiteral("连发后置延时"),batchDelaySpin);l->addLayout(f);
    auto updateEncoding=[f,enc,format]{enc->setVisible(format->currentIndex()==1);if(auto* caption=f->labelForField(enc))caption->setVisible(format->currentIndex()==1);};QObject::connect(format,&QComboBox::currentIndexChanged,&dialog,updateEncoding);updateEncoding();
    auto* input=named(new QPlainTextEdit(cmd.input),"commandInput");input->setAccessibleName(QStringLiteral("命令内容"));input->setFont(design::font(12,true));input->setPlaceholderText(QStringLiteral("HEX：AA 55 01（支持 {{addr}} 变量）；文本：输入待发送原文"));input->setMaximumHeight(110);auto* contentCaption=label(QStringLiteral("内容"));contentCaption->setBuddy(input);l->addWidget(contentCaption);l->addWidget(input);
    auto* cycle=named(new QCheckBox(QStringLiteral("周期设置（仅配置，载入后主动发送）")),"commandPeriodic");cycle->setChecked(cmd.periodic);l->addWidget(cycle);auto* schedule=rowLayout();auto* intervalValue=spin(1,86400000,cmd.intervalMs,"commandInterval");intervalValue->setSuffix(" ms");auto* countValue=spin(0,1000000,cmd.count,"commandCount");countValue->setSpecialValueText(QStringLiteral("持续"));countValue->setSuffix(QStringLiteral(" 次"));for(const auto& entry:{qMakePair(QStringLiteral("间隔"),intervalValue),qMakePair(QStringLiteral("次数 · 0 为持续"),countValue)}){auto* col=new QVBoxLayout;auto* caption=label(entry.first);caption->setBuddy(entry.second);col->addWidget(caption);col->addWidget(entry.second);schedule->addLayout(col,1);}l->addLayout(schedule);
    l->addStretch();auto* error=label({},"commandDialogError");error->setProperty("error",true);error->setWordWrap(true);l->addWidget(error);auto* buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);chineseButtons(buttons,QStringLiteral("保存命令"));l->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{QString e;if(input->toPlainText().size()>1024*1024)e=QStringLiteral("命令内容超过 1 Mi 字符上限。");else{QString validationText=input->toPlainText();if(format->currentIndex()==0&&validationText.contains(QStringLiteral("{{"))){static const QRegularExpression re(QStringLiteral("\\{\\{[^{}]+\\}\\}"));validationText.replace(re,QStringLiteral("00"));}const auto raw=encodePayload(validationText,format->currentIndex()==0,enc->currentText(),end->currentData().toString(),&e);if(e.isEmpty())appendChecksum(raw,crc->currentData().toString(),&e);}if(name->text().trimmed().isEmpty())e=QStringLiteral("命令名称不能为空。");if(!e.isEmpty()){error->setText(e);return;}dialog.accept();});if(dialog.exec()!=QDialog::Accepted)return;
    cmd.name=name->text().trimmed();cmd.group=groupCombo->currentText().trimmed();cmd.batchDelayMs=batchDelaySpin->value();cmd.input=input->toPlainText();cmd.hex=format->currentIndex()==0;cmd.encoding=enc->currentText();cmd.eol=end->currentData().toString();cmd.checksum=crc->currentData().toString();cmd.periodic=cycle->isChecked();cmd.intervalMs=intervalValue->value();cmd.count=countValue->value();if(add)commands.push_back(cmd);else commands[i]=cmd;refreshCommands();persistCommands();
}
void MainWindow::Impl::persistCommands(){QString error;if(!saveCommands(commands,&error))showError(error);}
void MainWindow::Impl::loadCommand(const Command& cmd){if(c->periodicActive()){showError(QStringLiteral("请先停止周期发送，再修改命令。"));return;}sendFormat->setCurrentIndex(cmd.hex?0:1);encoding->setCurrentText(cmd.encoding);selectEol(eol,cmd.eol);selectData(checksumCombo,cmd.checksum);sendInput->setPlainText(cmd.input);periodic->setChecked(cmd.periodic);interval->setValue(cmd.intervalMs);count->setValue(cmd.count);validateSend();}
void MainWindow::Impl::sendCommandDirect(const Command& cmd) {
    if(c->periodicActive()){showError(QStringLiteral("请先停止当前周期发送，再执行快捷指令。"));return;}
    if(!c->connected()){showError(QStringLiteral("请先建立连接或绑定端口后再发送指令。"));return;}
    if(workflowPage&&workflowPage->runner()->active()){showError(QStringLiteral("工作流运行中，请先停止流程再手动发送。"));return;}
    const auto vars=quickVarsInput?parseQuickVars(quickVarsInput->text()):QMap<QString,QString>{};
    const QString resolvedInput=substituteCommandVars(cmd.input,vars);
    QString err;
    auto bytes = encodePayload(resolvedInput, cmd.hex, cmd.encoding, cmd.eol, &err);
    if (err.isEmpty()) bytes = appendChecksum(bytes, cmd.checksum, &err);
    if (!err.isEmpty()) { showError(err); return; }
    std::optional<Endpoint> udpTarget;
    if(c->config().kind==TransportKind::Udp) udpTarget = Endpoint{toStd(remoteAddress->text().trimmed()), std::uint16_t(remotePort->value())};
    const auto clientId = clientTarget->currentData().toULongLong();
    const bool all = broadcast->isChecked();
    if (!c->send(bytes, clientId, all, udpTarget))
        showError(c->lastError().isEmpty() ? QStringLiteral("快捷指令发送失败；检查目标与队列状态。") : c->lastError());
    else
        q->statusBar()->showMessage(QStringLiteral("已发送快捷指令：%1（%2 B）").arg(cmd.name).arg(bytes.size()), 3000);
}
void MainWindow::Impl::validateSend() {
    QString error;
    const auto input = sendInput->toPlainText();
    if (input.size() > 1024 * 1024) { error=QStringLiteral("发送内容超过 1 Mi 字符上限，请缩短内容。"); payload.clear(); }
    else {
        payload = encodePayload(input,sendFormat->currentIndex()==0,encoding->currentText(),eol->currentData().toString(),&error);
        if (error.isEmpty() && !payload.isEmpty()) payload = appendChecksum(payload, checksumCombo->currentData().toString(), &error);
        else if (error.isEmpty() && payload.isEmpty() && checksumCombo->currentData().toString() != QStringLiteral("none")) payload = appendChecksum(payload, checksumCombo->currentData().toString(), &error);
    }
    payloadValid=error.isEmpty();encoding->setVisible(sendFormat->currentIndex()!=0);encoding->setEnabled(sendFormat->currentIndex()!=0&&!c->periodicActive());
    const auto crcTag = checksumLabel(checksumCombo->currentData().toString());
    validation->setText(error.isEmpty()?QStringLiteral("%1 字节%2 · 预览 %3%4 · Ctrl+Enter 发送 / 停止").arg(payload.size()).arg(crcTag.isEmpty()?QString():QStringLiteral("（含")+crcTag+QStringLiteral("）")).arg(hexBytes(payload.left(32))).arg(payload.size()>32?QStringLiteral(" …"):QString()):error);
    validation->setProperty("error",!payloadValid);validation->setToolTip(validation->text()+QStringLiteral("\n本地写出不等于对端确认。"));
    const bool server=c->config().kind==TransportKind::TcpServer;const bool target=!server||broadcast->isChecked()||clientTarget->currentData().toULongLong()!=0;
    const bool udp=profiles[profileIndex].kind==TransportKind::Udp;
    bool udpReady=true;
    if(udp){const auto host=remoteAddress->text().trimmed();udpReady=!host.isEmpty()&&host.size()<=253&&std::none_of(host.begin(),host.end(),[](QChar ch){return ch.isSpace();})&&remotePort->value()>0;
        udpTargetStatus->setText(!c->connected()?QStringLiteral("先绑定本地端口。"):
            !udpReady?QStringLiteral("填写目标 IP/域名和端口。"):
            QStringLiteral("点击发送即发往此目标；编辑不发送。"));
    }
    const bool leased=(workflowPage&&workflowPage->runner()->active())||(fileTransfer&&fileTransfer->active())||c->hasExclusiveSendLease();
    sendButton->setEnabled(!leased&&(c->periodicActive()||(c->connected()&&payloadValid&&target&&udpReady&&(udp||!payload.isEmpty()))));
    if(sendFileButton)sendFileButton->setEnabled(!leased&&!c->periodicActive()&&c->connected()&&target&&udpReady);
}
void MainWindow::Impl::send() {
    if(workspaceMode>0){if(pages->currentIndex()==0&&workspaceMode<=2)(workspaceMode==1?httpPage:webSocketPage)->triggerSend();return;}
    // The application shortcut also fires while a graph field has focus. An
    // idle workflow editor must never send the hidden workbench composer.
    if(pages->currentIndex()==3){showError(QStringLiteral("工作流页面不会触发工作台发送；请返回工作台明确发送。"));return;}
    if(workflowPage&&workflowPage->runner()->active()){showError(QStringLiteral("工作流运行中，请先停止流程再手动发送。"));return;}
    if(c->periodicActive()){c->stopPeriodic();updateState();return;}validateSend();if(!sendButton->isEnabled())return;
    std::optional<Endpoint> udpTarget;
    if(c->config().kind==TransportKind::Udp){udpTarget=Endpoint{toStd(remoteAddress->text().trimmed()),std::uint16_t(remotePort->value())};profiles[profileIndex].remoteAddress=udpTarget->address;profiles[profileIndex].remotePort=udpTarget->port;}
    const auto clientId=clientTarget->currentData().toULongLong();const bool all=broadcast->isChecked();const bool ok=periodic->isChecked()?c->startPeriodic(payload,interval->value(),count->value(),clientId,all,udpTarget):c->send(payload,clientId,all,udpTarget);
    if(!ok){showError(c->lastError().isEmpty()?QStringLiteral("发送请求未接受；检查目标与队列状态。"):c->lastError());return;}
    Command cmd;cmd.name=QDateTime::currentDateTime().toString("HH:mm:ss")+QStringLiteral(" · %1 B").arg(payload.size());cmd.input=sendInput->toPlainText();cmd.hex=sendFormat->currentIndex()==0;cmd.encoding=encoding->currentText();cmd.eol=eol->currentData().toString();cmd.checksum=checksumCombo->currentData().toString();cmd.periodic=periodic->isChecked();cmd.intervalMs=interval->value();cmd.count=count->value();history.prepend(cmd);
    auto historyBytes=[this]{qsizetype bytes=0;for(const auto& h:history)bytes+=h.input.size()*2+h.name.size()*2+128;return bytes;};
    while(history.size()>50 || historyBytes()>2*1024*1024)history.removeLast();
    historyBox->clear();for(const auto& h:history)historyBox->addItem(h.name);q->statusBar()->showMessage(QStringLiteral("请求已接受；实际 TX 以本地写出统计为准。"),3000);updateState();
}
void MainWindow::Impl::updateState() {
    if(!connectButton||!sendButton)return;
    const bool active=c->connected(),connecting=c->connecting(),running=c->periodicActive(),recording=c->recording();
    const QColor primaryInk=design::soft::colors(dark).accentInk;sendButton->setIcon(design::icon(running?design::Icon::Stop:design::Icon::Send,primaryInk,14));recordButton->setIcon(design::icon(c->recording()?design::Icon::Stop:design::Icon::Record,primaryInk,14));
    const auto kind=profiles[profileIndex].kind;
    transportTag->setText(kind==TransportKind::Serial?QStringLiteral("SERIAL"):kind==TransportKind::TcpClient?QStringLiteral("TCP CLIENT"):kind==TransportKind::TcpServer?QStringLiteral("TCP SERVER"):QStringLiteral("UDP"));
    title->setMaximumWidth(std::min(600,title->fontMetrics().horizontalAdvance(title->text())+3));title->setToolTip(title->text());
    eyebrow->setText(kind==TransportKind::Serial?QStringLiteral("SERIAL / UART"):QStringLiteral("NETWORK / ")+transportText(kind).toUpper());
    ordinaryMode->setChecked(!c->highSpeed());fastMode->setChecked(c->highSpeed());
    interfaceInfo->setText(kind==TransportKind::Serial?QStringLiteral("串口设备\n%1").arg(serialPort->currentText().isEmpty()?QStringLiteral("未选择端口"):serialPort->currentText()):QStringLiteral("本地 IPv4\n%1 · 接口速率未知").arg(localAddress->currentText()));
    for(int i=0;i<profileList->count();++i)profileList->item(i)->setData(Qt::UserRole+1,(i==profileIndex&&active)||(i==parkedProfile&&parkedController&&(parkedController->connected()||parkedController->connecting())));
    updateProfilePicker();
    const bool sequenceApplicable=kind==TransportKind::Udp;
    sequence->setEnabled(sequenceApplicable);seqOffset->setEnabled(sequenceApplicable);seqWindow->setEnabled(sequenceApplicable);seqBigEndian->setEnabled(sequenceApplicable);
    if(!sequenceApplicable)sequence->setChecked(false);
    const bool client=kind==TransportKind::TcpClient,udp=kind==TransportKind::Udp;
    const int localIdx=connectionLayout->indexOf(localFields);
    if(udp){if(udpTargetLayout->indexOf(remoteFields)<0){connectionLayout->removeWidget(remoteFields);udpTargetLayout->insertWidget(1,remoteFields,1);}}
    else if(localIdx>=0&&connectionLayout->indexOf(remoteFields)!=(client?localIdx:localIdx+1)){udpTargetLayout->removeWidget(remoteFields);connectionLayout->removeWidget(remoteFields);const int updatedLocal=connectionLayout->indexOf(localFields);connectionLayout->insertWidget(client?updatedLocal:updatedLocal+1,remoteFields);}
    for(QWidget* field:std::initializer_list<QWidget*>{remoteAddressCaption,remoteAddress,remotePortCaption,remotePort})remoteLayout->removeWidget(field);
    remoteLayout->addWidget(remoteAddressCaption,0,0);remoteLayout->addWidget(remoteAddress,udp?0:1,udp?1:0);
    remoteLayout->addWidget(remotePortCaption,udp?0:2,udp?2:0);remoteLayout->addWidget(remotePort,udp?0:3,udp?3:0);
    remoteLayout->setColumnStretch(0,udp?0:1);remoteLayout->setColumnStretch(1,udp?1:0);remotePort->setMaximumWidth(udp?100:QWIDGETSIZE_MAX);
    udpSendFields->setVisible(udp);
    q->findChild<QLabel*>("connectionConfigHeading")->setText(udp?QStringLiteral("本地接收绑定"):QStringLiteral("连接配置"));
    advancedForm->setRowVisible(timeout,client);
    for(QWidget* field:std::initializer_list<QWidget*>{sequence,seqOffset,seqBigEndian,seqWindow,q->findChild<QLabel*>("sequenceHelp")})advancedForm->setRowVisible(field,udp);
    int portRow=-1;QFormLayout::ItemRole portRole;localForm->getWidgetPosition(localPort,&portRow,&portRole);
    if(client&&portRow>=0){const auto taken=localForm->takeRow(localPort);delete taken.labelItem;delete taken.fieldItem;advancedForm->insertRow(0,localPortCaption,localPort);}
    else if(!client&&portRow<0){const auto taken=advancedForm->takeRow(localPort);delete taken.labelItem;delete taken.fieldItem;localForm->addRow(localPortCaption,localPort);}
    localForm->setRowVisible(udpBroadcastCheck,udp);
    if(multicastGroupEdit)localForm->setRowVisible(multicastGroupEdit,udp);
    if(tcpOptionsWidget&&tcpOptionsForm){
        const bool isTcp=(kind==TransportKind::TcpClient||kind==TransportKind::TcpServer);
        tcpOptionsWidget->setVisible(isTcp);
        tcpOptionsForm->setRowVisible(autoReconnectCheck,client);
        tcpOptionsForm->setRowVisible(reconnectIntervalSpin,client&&autoReconnectCheck&&autoReconnectCheck->isChecked());
        tcpOptionsWidget->setEnabled(!active&&!connecting);
    }
    serialFields->setVisible(kind==TransportKind::Serial);
    if(auto* pins=q->findChild<QWidget*>("serialPinsPanel")){pins->setVisible(kind==TransportKind::Serial);pins->setEnabled(!connecting);}
    if(rtsCheck)rtsCheck->setEnabled(!connecting&&flow->currentText()!=QStringLiteral("Hardware"));
    localFields->setVisible(kind!=TransportKind::Serial);framingWidget->setVisible(!udp);remoteFields->setVisible(client||kind==TransportKind::Udp);
    for(auto* field:{serialFields,localFields,framingWidget,remoteFields,advancedFields})field->setEnabled(!active&&!connecting);
    if(udp)remoteFields->setEnabled(!running&&!connecting);
    state->setText(connecting?(udp?QStringLiteral("绑定中 · 可取消"):QStringLiteral("连接中 · 可取消")):active?(c->config().kind==TransportKind::Udp?QStringLiteral("已绑定"):c->config().kind==TransportKind::TcpServer?QStringLiteral("监听中"):QStringLiteral("已连接")):(udp?QStringLiteral("未绑定"):QStringLiteral("未连接")));
    state->setProperty("connected",active);state->style()->unpolish(state);state->style()->polish(state);state->setToolTip(kind==TransportKind::Udp&&active?QStringLiteral("UDP 已绑定；对端在线状态未知"):state->text());
    if(active)endpoint->setText(QStringLiteral("本地端点：")+endpointText(c->localEndpoint()));else endpoint->setText(QStringLiteral("本地端点：未建立"));
    if(headerScope){
        QStringList liveTags;
        if(workflowPage&&workflowPage->runner()->active()) liveTags<<QStringLiteral("工作流运行中");
        if(bridgePage&&bridgePage->active()) liveTags<<QStringLiteral("端口桥接");
        if(modbusPage&&modbusPage->connected()) liveTags<<QStringLiteral("Modbus");
        if(mqttPage&&mqttPage->connected()) liveTags<<QStringLiteral("MQTT");
        if(mcpBridge&&mcpBridge->isListening()) liveTags<<QStringLiteral("MCP");
        const auto activeSessions = collectActiveSessions();
        for(const auto& s:activeSessions) liveTags<<fromStd(s.second->config().name);
        if(httpPage&&httpPage->session()->active()) liveTags<<QStringLiteral("HTTP");
        if(webSocketPage&&webSocketPage->session()->connected()) liveTags<<QStringLiteral("WebSocket");
        if(!liveTags.isEmpty()){
            if(liveTags.size()==1) headerScope->setText(QStringLiteral("● 活动会话：%1").arg(liveTags.front()));
            else headerScope->setText(QStringLiteral("● %1 个活动会话：%2").arg(liveTags.size()).arg(liveTags.mid(0,2).join(QStringLiteral(" / "))));
        } else if(activityController()->connecting()) {
            headerScope->setText(QStringLiteral("● 正在建立连接…"));
        } else {
            headerScope->setText(QStringLiteral("空闲 · 本地就绪"));
        }
    }
    refreshSessionTabs();
    connectButton->setText(connecting?QStringLiteral("取消连接"):active?(kind==TransportKind::Udp?QStringLiteral("解除绑定"):kind==TransportKind::TcpServer?QStringLiteral("停止监听"):QStringLiteral("断开连接")):(kind==TransportKind::Serial?QStringLiteral("打开串口"):kind==TransportKind::TcpServer?QStringLiteral("开始监听"):kind==TransportKind::Udp?QStringLiteral("绑定端口"):QStringLiteral("连接设备")));
    const bool server=active&&c->config().kind==TransportKind::TcpServer;clientTarget->setVisible(server);broadcast->setVisible(server);disconnectClient->setVisible(server);
    const auto selected=clientTarget->currentData().toULongLong();const auto clients=c->clients();
    {const QSignalBlocker block(clientTarget);clientTarget->clear();clientTarget->addItem(QStringLiteral("选择客户端"),QVariant::fromValue(qulonglong(0)));for(const auto& client:clients)clientTarget->addItem(QStringLiteral("#%1 · %2").arg(client.id).arg(endpointText(client.peer)),QVariant::fromValue(qulonglong(client.id)));int index=clientTarget->findData(QVariant::fromValue(selected));clientTarget->setCurrentIndex(index<0?0:index);}
    updateTargetState();
    sendInput->setEnabled(!running);sendFormat->setEnabled(!running);eol->setEnabled(!running);checksumCombo->setEnabled(!running);periodicFields->setEnabled(!running);sendButton->setText(running?QStringLiteral("停止"):QStringLiteral("发送"));sendButton->setToolTip(running?QStringLiteral("停止周期发送 · 已发 %1 次").arg(c->periodicSent()):QStringLiteral("发送数据 · Ctrl+Enter"));
    recordButton->setEnabled(recording||active);recordButton->setText(recording?QStringLiteral("停止记录"):QStringLiteral("开始记录"));recordFields->setEnabled(!recording);
    {const QSignalBlocker a(high),b(paused);high->setChecked(c->highSpeed());paused->setChecked(c->displayPaused());}
    const bool hs=c->highSpeed();
    if(hs){
        notice->setText(recording
            ? QStringLiteral("●  高速采集抽样中（每周期 ≤20 条 / 上限 2,000 条）· 文本预览不能重建完整流 · 全量原始字节正无损写入 .pbc")
            : active
                ? QStringLiteral("●  高速采集抽样中（每周期 ≤20 条 / 上限 2,000 条）· 文本预览不能重建完整流 · 原始落盘未开启")
                : QStringLiteral("●  高速采集抽样模式（每周期 ≤20 条 / 上限 2,000 条）· 文本预览不能重建完整流 · 连接后可一键开启 .pbc 录制"));
    }else{
        notice->setText(udp?QStringLiteral("●  UDP 数据报 · 保留每包边界、来源地址和端口"):QStringLiteral("●  普通显示 · 原始字节保留；流式读取块"));
    }
    notice->setToolTip(QStringLiteral("普通调试：最多 10 MiB / 50,000 行，完整文本流。\n高速采集：每周期最多 20 条样本、缓存上限 2 MiB / 2,000 行，防止大流量卡死 UI；显示省略不等于网络丢失，需完整保存请开启 .pbc 录制。"));
    if(c->displayPaused())notice->setText(notice->text()+QStringLiteral("  当前显示冻结；接收、统计、记录继续。恢复后解码状态重置。"));
    if(noticeBar){
        if(noticeBar->property("highSpeed").toBool()!=hs){
            noticeBar->setProperty("highSpeed",hs);
            noticeBar->style()->unpolish(noticeBar);noticeBar->style()->polish(noticeBar);
            notice->style()->unpolish(notice);notice->style()->polish(notice);
        }
        if(highSpeedRecordAction){
            highSpeedRecordAction->setVisible(hs&&(active||recording));
            highSpeedRecordAction->setText(recording?QStringLiteral("停止 .pbc 录制"):QStringLiteral("一键开启 .pbc 录制"));
            highSpeedRecordAction->setProperty("primary",!recording);
            highSpeedRecordAction->style()->unpolish(highSpeedRecordAction);highSpeedRecordAction->style()->polish(highSpeedRecordAction);
        }
        if(exitHighSpeedAction)exitHighSpeedAction->setVisible(hs);
        noticeBar->setVisible(hs||c->displayPaused());
    }
    auto* textTabBtn=q->findChild<QPushButton*>("dataViewTab1");
    if(textTabBtn){
        const QString baseText=udp?QStringLiteral("文本预览"):QStringLiteral("文本流");
        textTabBtn->setText(hs?QStringLiteral("%1 (已暂停)").arg(baseText):baseText);
        textTabBtn->setToolTip(hs?QStringLiteral("高速采集抽样模式下暂停文本流拼接以防卡顿；请查看「数据样本」或切回「普通调试」"):QStringLiteral("按当前编码连续显示收发文本流"));
    }
    streamView->setPlaceholderText(hs
        ? QStringLiteral("当前处于「高速采集」抽样模式：为防止大流量刷屏卡顿，已暂停连续文本流拼接。\n\n• 请在「数据样本」页签查看实时抽样帧；\n• 需要完整无损原始数据时，请点击「一键开启 .pbc 录制」；\n• 需要查看连续文本日志时，请点击顶部「普通调试」。")
        : udp
            ? QStringLiteral("数据报文本预览；每包来源及边界请查看数据样本。")
            : QStringLiteral("连接后按当前编码显示收发文本流；RX 为绿色，TX 为橙色。"));
    if(active&&(!waveformPlot||!waveformPlot->replayMode()))analysisPipeline.attach(c);
    if(!active&&batchRunning)stopBatchSend(QStringLiteral("连接已断开，批量发送已停止"));
    updateBatchControls();
    validateSend();
}
void MainWindow::Impl::updateTargetState() {
    const bool server=c->connected()&&c->config().kind==TransportKind::TcpServer;
    const bool running=c->periodicActive();const auto selected=clientTarget->currentData().toULongLong();
    const auto clients=c->clients();const bool live=selected!=0&&std::any_of(clients.begin(),clients.end(),[selected](const ClientInfo& client){return client.id==selected;});
    clientTarget->setEnabled(!running&&!broadcast->isChecked());broadcast->setEnabled(!running);
    disconnectClient->setEnabled(server&&live&&!running);
    validateSend();
}
void MainWindow::Impl::appendTextSegments(std::deque<RecordModel::TextSegment> segments) {
    const bool allowAnsi=(!textFormat||textFormat->currentIndex()==0);
    for(const auto& segment:segments){
        const auto previous=streamView->document()->characterCount();QTextCursor cursor(streamView->document());cursor.movePosition(QTextCursor::End);
        int insertedChars=0;
        if(allowAnsi&&segment.direction==Direction::Receive){
            const auto spans=ansiParser.feed(segment.text,dark);
            for(const auto& span:spans){
                QTextCharFormat format;
                format.setForeground(span.hasFg?span.fg:textInk(Direction::Receive));
                format.setBackground(span.hasBg?span.bg:textFill(Direction::Receive));
                format.setFontWeight(span.bold?QFont::Bold:QFont::Medium);
                format.setProperty(QTextFormat::UserProperty,int(Direction::Receive));
                if(span.hasFg||span.hasBg){
                    format.setProperty(QTextFormat::UserProperty+1,true);
                }else{
                    const QColor kw=ui::AnsiSgrParser::keywordHighlightColor(span.text,dark);
                    if(kw.isValid()){
                        format.setForeground(kw);
                        format.setFontWeight(QFont::DemiBold);
                        format.setProperty(QTextFormat::UserProperty+1,true);
                    }
                }
                cursor.insertText(span.text,format);
                insertedChars+=span.text.size();
            }
        }else{
            QTextCharFormat format;
            format.setForeground(textInk(segment.direction));format.setBackground(textFill(segment.direction));format.setFontWeight(QFont::Medium);
            format.setProperty(QTextFormat::UserProperty,int(segment.direction));cursor.insertText(segment.text,format);
            insertedChars=segment.text.size();
        }
        const auto trimmed=previous+insertedChars-streamView->document()->characterCount();if(trimmed>0)streamOmittedCharacters+=std::uint64_t(trimmed);
        if(streamView->document()->characterCount()>1024*1024){const int amount=streamView->document()->characterCount()-1024*1024;streamOmittedCharacters+=amount;QTextCursor trim(streamView->document());trim.setPosition(0);trim.setPosition(amount,QTextCursor::KeepAnchor);trim.removeSelectedText();trim.insertText(QStringLiteral("[文本显示达到上限，前部已裁剪]\n"));}
    }
    if(autoScroll->isChecked())streamView->moveCursor(QTextCursor::End);
}
void MainWindow::Impl::recolorText(){
    for(const auto& entry:{qMakePair("textRxLegend",Direction::Receive),qMakePair("textTxLegend",Direction::Transmit)})q->findChild<QLabel*>(entry.first)->setStyleSheet(QStringLiteral("color:%1;background:%2;padding:3px 7px;border-radius:3px;font-weight:600;").arg(textInk(entry.second).name(),textFill(entry.second).name()));
    struct Span{int start,length,direction;bool customColor;};std::vector<Span> spans;
    for(auto block=streamView->document()->begin();block.isValid();block=block.next())for(auto it=block.begin();!it.atEnd();++it){const auto fragment=it.fragment();if(fragment.isValid())spans.push_back({fragment.position(),fragment.length(),fragment.charFormat().property(QTextFormat::UserProperty).toInt(),fragment.charFormat().property(QTextFormat::UserProperty+1).toBool()});}
    QTextCursor cursor(streamView->document());cursor.beginEditBlock();for(const auto& span:spans){if(span.customColor)continue;cursor.setPosition(span.start);cursor.setPosition(span.start+span.length,QTextCursor::KeepAnchor);QTextCharFormat format;format.setForeground(textInk(Direction(span.direction)));format.setBackground(textFill(Direction(span.direction)));cursor.mergeCharFormat(format);}cursor.endEditBlock();
}
void MainWindow::Impl::renderTextPreview(){
    if(!model||!streamView)return;
    ansiParser.reset();
    model->setStreamFormat(textFormat->currentIndex());streamView->clear();streamOmittedCharacters=0;
    if(!c->highSpeed())appendTextSegments(model->takeStreamSegments());else model->takeStreamSegments();
}
void MainWindow::Impl::snapshot(bool forceMetrics) {
    if(stateDirty){stateDirty=false;updateState();forceMetrics=true;}
    pollExport();pollSamples();pollStorage();pollDelete();pollReplay();
    pumpBackgroundTabs();
    auto records=c->takeDisplayRecords();const auto stats=c->statistics();
    if(!waveformPlot||!waveformPlot->replayMode()){
        analysisPipeline.attach(c);
        const auto batch=analysisPipeline.poll();
        if(!batch.decodedFrames.isEmpty()||!batch.samples.isEmpty()||batch.gapOccurred||batch.slotFull)
            applyAnalysisBatch(batch);
        else if(waveformPlot)
            waveformPlot->setAnalysisSlotStatus(false,{});
    }
    if(!c->displayPaused()){
        std::vector<DataRecord> contiguous;
        std::deque<RecordModel::TextSegment> text;
        auto flush=[&]{if(!contiguous.empty()){model->append(contiguous,c->highSpeed());auto segments=model->takeStreamSegments();for(auto& segment:segments)text.push_back(std::move(segment));contiguous.clear();}};
        // This lifetime ordinal advances for every admitted record, including
        // display-omitted RX/TX/SYSTEM records. resetStatistics does not reset it.
        // Reset decoders only at an actual discontinuity, at its batch boundary.
        for(const auto& record:records){
            if(lastDisplaySequence&&record.sequence!=lastDisplaySequence+1){flush();model->resetDecoders();ansiParser.reset();if(!c->highSpeed())text.push_back({Direction::System,QStringLiteral("\n[显示记录不连续；跨块解码状态已重置]\n")});}
            contiguous.push_back(record);lastDisplaySequence=record.sequence;
        }
        flush();
        if(!text.empty()&&!c->highSpeed())appendTextSegments(std::move(text));
        if(!records.empty()&&autoScroll->isChecked())table->scrollToBottom();
    }
    // Keep sample consumption and job polling at 20 Hz. Counters/layouts need
    // only four refreshes per second; explicit user actions render immediately.
    const bool refreshMetrics=forceMetrics||!metricsClock.isValid()||metricsClock.elapsed()>=250;
    if(refreshMetrics){
    metricsClock.restart();
    auto number=[this](const QString& value,const QString& unit){return QStringLiteral("<span style='font-size:24px'>%1</span><span style='font-size:12px;color:%3'> %2</span>").arg(value,unit,design::soft::colors(dark).muted.name());};
    rxMetric->setText(number(QString::number(stats.rxBytesPerSecond/1e6,'f',3),QStringLiteral("MB/s")));
    txRate->setText(QStringLiteral("TX %1 MB/s · 有效负载").arg(stats.txBytesPerSecond/1e6,0,'f',3));
    if(inlineStats)inlineStats->setText(QStringLiteral("RX %1 · TX %2 · %3 MB/s").arg(bytesLabel(double(stats.rxBytes)),bytesLabel(double(stats.txBytes)),QString::number(stats.rxBytesPerSecond/1e6,'f',3)));
    if(modemStatus&&profiles[profileIndex].kind==TransportKind::Serial){
        if(c->connected()&&c->config().kind==TransportKind::Serial){
            const auto ms=c->modemSignals();
            modemStatus->setText(QStringLiteral("CTS %1 · DSR %2").arg(ms.cts?QStringLiteral("1"):QStringLiteral("0"),ms.dsr?QStringLiteral("1"):QStringLiteral("0")));
            modemStatus->setToolTip(QStringLiteral("CTS=%1  DSR=%2  DCD=%3  RI=%4").arg(int(ms.cts)).arg(int(ms.dsr)).arg(int(ms.dcd)).arg(int(ms.rng)));
        }else modemStatus->setText(QStringLiteral("CTS - · DSR -"));
    }
    const auto shownKind=c->connected()?c->config().kind:profiles[profileIndex].kind;
    q->findChild<QLabel*>("packetRateCaption")->setText(shownKind==TransportKind::Udp?QStringLiteral("UDP 数据报率"):shownKind==TransportKind::TcpServer?QStringLiteral("TCP 客户端数"):QStringLiteral("累计接收字节"));
    ppsMetric->setText(shownKind==TransportKind::Udp?number(QString::number(stats.datagramsPerSecond/1000,'f',1),QStringLiteral("kpps")):shownKind==TransportKind::TcpServer?number(QString::number(c->clients().size()),QStringLiteral("客户端")):number(bytesLabel(stats.rxBytes).section(' ',0,0),bytesLabel(stats.rxBytes).section(' ',1)));
    metricTags[0]->setText(c->highSpeed()?QStringLiteral("HIGH SPEED"):QStringLiteral("LIVE"));metricTags[1]->setText(shownKind==TransportKind::Udp?QStringLiteral("UDP"):shownKind==TransportKind::TcpServer?QStringLiteral("CLIENTS"):QStringLiteral("BYTES"));metricTags[2]->setText(QStringLiteral("SEQ CHECK"));metricTags[3]->setText(QStringLiteral("BINARY"));
    metricNotes[1]->setText(shownKind==TransportKind::Udp?QStringLiteral("实际接收 · %1 数据报").arg(stats.rxDatagrams):shownKind==TransportKind::TcpServer?QStringLiteral("独立来源 · 定向 / 广播"):QStringLiteral("应用实际收到的字节"));
    const auto missingRatio=stats.sequenceExpected?QStringLiteral("%1%").arg(double(stats.sequenceMissing)*100/double(stats.sequenceExpected),0,'f',4):QStringLiteral("未知（无已确认位置）");
    metricNotes[2]->setText(stats.sequenceEnabled?QStringLiteral("缺失率 %1 · 乱序 %2").arg(missingRatio).arg(stats.sequenceReordered):QStringLiteral("未配置协议序号"));
    lossMetric->setToolTip(QStringLiteral("缺失率 = 已确认缺失 / 已确认序号位置；分母 %1，待观察窗口、重复观察不计入分母。").arg(stats.sequenceExpected));
    lossMetric->setText(stats.sequenceEnabled?QString::number(stats.sequenceMissing):QStringLiteral("未知 / 未启用"));
    recordMetric->setText(c->recording()?QStringLiteral("记录中"):QStringLiteral("未开启"));
    queueStatus->setText(QStringLiteral("记录队列  %1 / %2").arg(bytesLabel(stats.recordingQueueBytes),bytesLabel(double(recordQueue->value())*1024*1024)));
    queueMeter->setValue(int(std::min(1000.0,double(stats.recordingQueueBytes)*1000/(double(recordQueue->value())*1024*1024))));
    healthTitle->setText(stats.applicationDroppedRecords||stats.recordingFailures?QStringLiteral("●  接收管线异常"):c->connected()?QStringLiteral("●  接收管线运行中"):QStringLiteral("●  接收管线待命"));
    healthDetail->setText(QStringLiteral("显示队列 %1 · 待发送 %2").arg(bytesLabel(stats.sampleQueueBytes),bytesLabel(stats.pendingSendBytes)));
    queueStatus->setToolTip(QStringLiteral("实际系统缓冲：接收 %1 / 发送 %2；接口速度未知。").arg(stats.actualReceiveBufferBytes?bytesLabel(stats.actualReceiveBufferBytes):QStringLiteral("未知"),stats.actualSendBufferBytes?bytesLabel(stats.actualSendBufferBytes):QStringLiteral("未知")));
    diagnosticValues[2]->setText(bytesLabel(stats.rxBytes));diagnosticValues[3]->setText(QStringLiteral("%1 数据报").arg(stats.receiveTruncatedDatagrams));diagnosticValues[4]->setText(QStringLiteral("%1 条 / %2").arg(stats.applicationDroppedRecords).arg(bytesLabel(stats.applicationDroppedBytes)));diagnosticValues[5]->setText(c->recording()?QStringLiteral("%1 · %2 失败").arg(bytesLabel(stats.recordedBytes)).arg(stats.recordingFailures):QStringLiteral("未开启 · %1 失败").arg(stats.recordingFailures));diagnosticValues[6]->setText(QStringLiteral("%1 条省略").arg(stats.displayOmitted));
    retained->setToolTip(QStringLiteral("保留 %1 行 / %2 · 缓存裁剪 %3 · 管线省略 %4 · 文本裁剪 %5 字符").arg(model->rowCount()).arg(bytesLabel(model->retainedBytes())).arg(model->omitted()).arg(stats.displayOmitted).arg(streamOmittedCharacters));
    retained->setText(QStringLiteral("%1 · 显示 %2 条 · %3 · 裁剪 %4 / 省略 %5").arg(c->highSpeed()?QStringLiteral("[高速抽样 ≤20/周期]"):QStringLiteral("[普通全量]")).arg(model->rowCount()).arg(bytesLabel(model->retainedBytes())).arg(model->omitted()).arg(stats.displayOmitted));
    const auto diagnosticText=QStringLiteral("接收与记录诊断\n\n网络丢失：无法直接判断（需要发送端或系统计数）\n\n应用实际 RX：%1 B · UDP %2 数据报\n应用队列丢弃：%3 条 / %4 B\n记录失败：%5 · 已记录 %6 B / %7 条\n记录队列峰值：%8\n显示管线省略：%9 · UI 缓存裁剪：%10\n\n协议序号：%11\n%12\n\n显示抽样、暂停、缓存裁剪不是网络丢失；记录未开启时不能证明原始数据完整。")
        .arg(stats.rxBytes).arg(stats.rxDatagrams).arg(stats.applicationDroppedRecords).arg(stats.applicationDroppedBytes).arg(stats.recordingFailures).arg(stats.recordedBytes).arg(stats.recordedRecords).arg(bytesLabel(stats.recordingQueueHighWater)).arg(stats.displayOmitted).arg(model->omitted()).arg(stats.sequenceEnabled?QStringLiteral("已显式启用 uint64 测试序号分析"):QStringLiteral("未知 / 未启用"))
        .arg(stats.sequenceEnabled?QStringLiteral("窗口确认缺失 %1 · 重复 %2 · 乱序 %3").arg(stats.sequenceMissing).arg(stats.sequenceDuplicates).arg(stats.sequenceReordered):QStringLiteral("请仅在数据含协议/测试序号时配置；内部记录 # 不用于推断丢帧。"));
    diagnostics->setText(diagnosticText+QStringLiteral("\nUDP 接收截断：%1 数据报（独立于应用队列丢弃）\n%2").arg(stats.receiveTruncatedDatagrams).arg(stats.sequenceEnabled?QStringLiteral("序号缺失率 %1；已确认位置 %2，待观察窗口与重复不计入分母。").arg(missingRatio).arg(stats.sequenceExpected):QStringLiteral("未启用序号分析，不计算缺失率。")));
    q->findChild<QWidget*>("diagnosticsPanel")->setAccessibleDescription(diagnostics->text());
    metricNotes[3]->setText(stats.recordedBytes?QStringLiteral("累计已记录 %1 · %2 失败").arg(bytesLabel(stats.recordedBytes)).arg(stats.recordingFailures):QStringLiteral("开启后保存原始字节与索引"));
    q->findChild<QPushButton*>("dataViewTab0")->setText(QStringLiteral("数据样本  %1").arg(proxy->rowCount()));
    if(autoReplyCountLabel)autoReplyCountLabel->setText(QStringLiteral("已应答 %1").arg(c->autoReplyCount()));
    if(httpPage&&httpPage->authenticationSession()->active())footer->setText(QStringLiteral("正在进行OAuth/OIDC认证（业务请求未发送）"));
    else if(httpPage&&httpPage->backendApiSession()->active())footer->setText(QStringLiteral("正在获取后端接口定义（业务请求未发送）"));
    else if(httpPage&&httpPage->session()->active())footer->setText(QStringLiteral("HTTP手动调试  |  ")+httpPage->summary());
    else if(webSocketPage&&webSocketPage->session()->active())footer->setText(QStringLiteral("WebSocket手动调试  |  ")+webSocketPage->summary());
    else if(bridgePage&&bridgePage->active())footer->setText(QStringLiteral("端口桥接  |  ")+bridgePage->summary());
    else if(workflowPage&&workflowPage->runner()->active())footer->setText(QStringLiteral("工作流运行中  |  %1").arg(workflowPage->runner()->resourceSummary()));
    else if(pages->currentIndex()==0&&workspaceMode==3&&bridgePage)footer->setText(QStringLiteral("端口桥接  |  ")+bridgePage->summary());
    else if(pages->currentIndex()==0&&workspaceMode==4&&modbusPage)footer->setText(QStringLiteral("Modbus 寄存器工作台  |  ")+QString(modbusPage->connected()?QStringLiteral("独立会话已连接"):QStringLiteral("独立会话待命")));
    else if(pages->currentIndex()==0&&workspaceMode==5&&mqttPage)footer->setText(QStringLiteral("MQTT 3.1.1 客户端  |  ")+QString(mqttPage->connected()?QStringLiteral("独立会话已连接"):QStringLiteral("独立会话待命")));
    else if(pages->currentIndex()==0&&workspaceMode>0&&workspaceMode<=2&&!activityController()->connected()&&!activityController()->connecting())footer->setText((workspaceMode==1?QStringLiteral("HTTP手动调试  |  "):QStringLiteral("WebSocket手动调试  |  "))+(workspaceMode==1?httpPage:webSocketPage)->summary());
    else footer->setText(QStringLiteral("%1  |  RX %2 B · TX %3 B  |  %4  |  周期已发 %5").arg(state->text()).arg(stats.rxBytes).arg(stats.txBytes).arg(c->recording()?QStringLiteral("原始记录中"):QStringLiteral("原始记录未开启")).arg(c->periodicSent()));
    if(parkedController)footer->setText(footer->text()+QStringLiteral("  |  后台 %1 · %2 · RX %3 B").arg(fromStd(profiles[parkedProfile].name),parkedController->connected()?endpointText(parkedController->localEndpoint()):QStringLiteral("已停止")).arg(parkedController->statistics().rxBytes));
    capacity->setText(QStringLiteral("按当前 RX+TX：%1 / 小时\n时长预计：%2").arg(bytesLabel((stats.rxBytesPerSecond+stats.txBytesPerSecond)*3600)).arg(duration->value()?bytesLabel((stats.rxBytesPerSecond+stats.txBytesPerSecond)*duration->value()):QStringLiteral("手动停止，时长未知")));
    if(stats.applicationDroppedRecords||stats.recordingFailures){banner->setText(QStringLiteral("管线异常：应用丢弃 %1 条；记录失败 %2。检查接收诊断和实际采集完整性。").arg(stats.applicationDroppedRecords).arg(stats.recordingFailures));banner->show();}
    }
    if(++ticks%5==0)trend->sample(stats.rxBytesPerSecond);
    if(ticks%20==0){updateStorage();if(pages->currentIndex()==1)refreshCaptures();}
    if(c->periodicActive())sendButton->setToolTip(QStringLiteral("停止周期发送 · 已发 %1 次").arg(c->periodicSent()));
}
void MainWindow::Impl::inspect() {
    const auto source=proxy->mapToSource(table->currentIndex()).siblingAtColumn(0);
    const auto* r=source.isValid()&&table->selectionModel()->hasSelection()?model->record(source.row()):nullptr;
    q->findChild<QPushButton*>("copyInspectorBytes")->setEnabled(r!=nullptr);q->findChild<QPushButton*>("copyRecord")->setEnabled(r!=nullptr);
    if(auto* exp=q->findChild<QPushButton*>("expandInspectorBytes"))exp->setEnabled(r!=nullptr);
    if(!r){
        if(emptyInspectorRendered)return;
        emptyInspectorRendered=true;
        inspectedIndex=QPersistentModelIndex{};inspectedPage=0;
        inspectedOrdinal=0;{const QSignalBlocker block(bytePage);bytePage->setRange(1,1);bytePage->setValue(1);bytePage->setSuffix(" / 1");}bytePage->setEnabled(false);byteSummary->setText(QStringLiteral("未选择记录"));byteSummary->setToolTip({});byteView->clear();byteOffsets->clear();byteAscii->clear();byteUtf8->clear();if(byteGbk)byteGbk->clear();byteTextStatus->setText(QStringLiteral("中文请查看 UTF-8 或 GBK；ASCII 的点表示非可打印字节。"));byteRange->setText(QStringLiteral("选择记录后显示预览范围"));updateSelectedRecordParserBreakdown(nullptr);return;}
    emptyInspectorRendered=false;
    const int requestedPage=inspectedOrdinal==r->sequence?bytePage->value():1;
    // Retained records are immutable. Front eviction changes their row number,
    // not their bytes; a persistent index tracks the selected record across it.
    if(inspectedIndex==source&&inspectedPage==requestedPage&&inspectedDark==dark)return;
    inspectedIndex=source;inspectedPage=requestedPage;inspectedDark=dark;
    const auto raw=recordBytes(*r);const int pagesCount=std::max(1,int((raw.size()+4095)/4096));
    const bool changedRecord=inspectedOrdinal!=r->sequence;
    {const QSignalBlocker block(bytePage);bytePage->setMaximum(pagesCount);if(changedRecord)bytePage->setValue(1);bytePage->setSuffix(QStringLiteral(" / %1").arg(pagesCount));}inspectedOrdinal=r->sequence;bytePage->setEnabled(pagesCount>1);
    const int offset=(bytePage->value()-1)*4096;const int shown=int(std::min<qsizetype>(4096,raw.size()-offset));
    const auto timestamp=QDateTime::fromMSecsSinceEpoch(qint64(r->timestampUs/1000));
    byteSummary->setText(QStringLiteral("<div style='font-size:12px'><b>#%1 · %2</b> <span style='color:%3'>%4 · 实际长度 %5 B</span></div><div style='font-size:11px;color:%3;margin-top:2px'>%6 · %7</div>").arg(r->sequence,3,10,QChar('0')).arg(recordDirection(r->direction),design::soft::colors(dark).muted.name(),r->transport==TransportKind::Udp?QStringLiteral("UDP 数据报"):r->transport==TransportKind::Serial?QStringLiteral("串口数据帧"):QStringLiteral("TCP 数据帧")).arg(raw.size()).arg(timestamp.toString("hh:mm:ss.zzz"),endpointText(r->peer).toHtmlEscaped()));
    byteSummary->setToolTip(timestamp.toString(Qt::ISODateWithMs)+'\n'+endpointText(r->peer));
    QString dump,offsets,ascii;for(int start=0;start<shown;start+=8){const auto line=raw.mid(offset+start,std::min(8,shown-start));offsets+=QStringLiteral("%1\n").arg(offset+start,4,16,QChar('0'));dump+=hexBytes(line)+'\n';for(unsigned char ch:line)ascii+=ch>=32&&ch<=126?QChar(ch):QChar('.');}
    byteView->setPlainText(dump);byteOffsets->setPlainText(offsets);byteAscii->setPlainText(ascii);
    const auto textPage=byteTextPage(QByteArrayView(raw),offset,shown);byteUtf8->setPlainText(textPage.text);
    const auto gbkPage=gbkTextPage(QByteArrayView(raw),offset,shown);if(byteGbk)byteGbk->setPlainText(gbkPage.text);
    byteTextStatus->setText(textPage.invalidUtf8?QStringLiteral("存在无效 UTF-8 字节，显示 �；请核对 HEX 或设备编码。"):
        QStringLiteral("UTF-8 文本 · 控制字节用 \\xNN 表示；ASCII 仅显示单字节字符。"));
    byteTextStatus->setToolTip(QStringLiteral("文本解码字节范围 [%1, %2)；跨页字符完整显示在起始字节所在页，下一页跳过续字节。HEX/ASCII 范围仍严格按 4096 字节分页，复制保持原始字节。").arg(textPage.begin).arg(textPage.end));
    if(changedRecord&&!textPage.invalidUtf8&&std::any_of(textPage.text.begin(),textPage.text.end(),[](QChar ch){return ch.unicode()>127;}))q->findChild<QTabWidget*>("byteFormatTabs")->setCurrentIndex(2);
    else if(changedRecord&&textPage.invalidUtf8&&!gbkPage.invalidUtf8&&std::any_of(gbkPage.text.begin(),gbkPage.text.end(),[](QChar ch){return ch.unicode()>127;}))q->findChild<QTabWidget*>("byteFormatTabs")->setCurrentIndex(3);
    if(changedRecord)revealByteText();
    QList<QTextEdit::ExtraSelection> highlights;if(shown){QTextEdit::ExtraSelection firstBytes;firstBytes.cursor=QTextCursor(byteView->document());firstBytes.cursor.setPosition(std::min(4,shown)*3-1,QTextCursor::KeepAnchor);firstBytes.format.setForeground(design::soft::colors(dark).accent);firstBytes.format.setFontWeight(QFont::DemiBold);highlights.push_back(firstBytes);}byteView->setExtraSelections(highlights);
    byteRange->setText(!shown?QStringLiteral("0 B · 空数据报"):pagesCount>1?QStringLiteral("%1–%2 / %3 B · 第 %4/%5 页，可翻页或点「完整查看」").arg(offset).arg(offset+shown-1).arg(raw.size()).arg(bytePage->value()).arg(pagesCount):QStringLiteral("%1–%2 / %3 B").arg(offset).arg(offset+shown-1).arg(raw.size()));byteRange->setToolTip(QStringLiteral("每页最多 4096 字节，页内可滚动；点击「完整查看」可在大弹窗中查看全部字节，复制按钮复制完整原始 HEX。"));
    updateSelectedRecordParserBreakdown(r);
}
void MainWindow::Impl::toggleRecording() {
    if(c->recording()){c->stopRecording();updateState();refreshCaptures();return;}if(!c->connected())return;
    RecordingOptions options;options.directory=toStd(recordDirectory->text().trimmed());options.rotateBytes=std::uint64_t(rotation->value())*1024*1024;options.durationSeconds=std::uint32_t(duration->value());options.queueBytes=std::size_t(recordQueue->value())*1024*1024;QString error;
    if(options.directory.empty()){showError(QStringLiteral("请选择采集目录。"));return;}if(!c->startRecording(options,&error))showError(error);updateState();updateStorage();
}
void MainWindow::Impl::updateStorage() {
    const auto requested=recordDirectory->text().trimmed();
    if(requested!=storageResultPath)storage->setText(QStringLiteral("实际可用空间：正在后台查询…"));
    if(storageJob){pendingStoragePath=requested;return;}
    storageJob=std::make_shared<StorageJob>();storageJob->requestedPath=requested;const auto job=storageJob;
    // Keep the latest successful result visible during periodic background queries.
    if(storage->text().isEmpty()){storage->setText(QStringLiteral("实际可用空间：正在后台查询…"));}
    q->setProperty("storageQueryActive",true);
    if(!storageWorker.submit([job]{
        try {
            QString path=job->requestedPath;
            for(int depth=0;depth<64&&!path.isEmpty()&&!job->cancel.load(std::memory_order_relaxed);++depth){if(QFileInfo::exists(path))break;const auto parent=QFileInfo(path).absolutePath();if(parent==path){path.clear();break;}path=parent;}
            if(!job->cancel.load(std::memory_order_relaxed)){
                const QStorageInfo info(path);job->result=info.isValid()&&info.isReady()?QStringLiteral("实际可用空间：%1\n卷：%2").arg(bytesLabel(double(info.bytesAvailable())),info.rootPath()):QStringLiteral("可用空间：未知（目录卷不可查询）");
            }
        } catch(...) {job->result=QStringLiteral("可用空间：未知（查询失败）");}
        job->complete();
    })){job->result=QStringLiteral("可用空间：未知（后台查询不可用）");job->complete();}
}
void MainWindow::Impl::pollStorage() {
    if(!storageJob||!storageJob->finished.load(std::memory_order_acquire))return;
    const auto job=std::move(storageJob);q->setProperty("storageQueryActive",false);
    if(job->requestedPath==recordDirectory->text().trimmed()){
        storage->setText(job->result);storageResultPath=job->requestedPath;
    }
    const auto next=std::move(pendingStoragePath);pendingStoragePath.clear();if(!next.isNull()&&next!=job->requestedPath)updateStorage();
}
void MainWindow::Impl::exportSamples() {
    if(sampleJob){showError(QStringLiteral("已有样本导出任务，请等待或取消。"));return;}
    const QString enc=receiveEncoding?receiveEncoding->currentText():QStringLiteral("UTF-8");
    const bool preferText=(dataTabs&&dataTabs->currentIndex()==1)||(displayFormat&&displayFormat->currentIndex()==1);
    const QString defaultFile=preferText?QStringLiteral("samples.txt"):QStringLiteral("samples.json");
    const QString filters=preferText
        ? QStringLiteral("文本日志 (*.txt);;纯文本流（仅内容） (*.log);;CSV 表格 (*.csv);;JSON 数据（含文本与 HEX） (*.json)")
        : QStringLiteral("JSON 数据（含文本与 HEX） (*.json);;文本日志 (*.txt);;纯文本流（仅内容） (*.log);;CSV 表格 (*.csv)");
    const auto path=QFileDialog::getSaveFileName(q,QStringLiteral("导出保留的实际显示样本"),defaultFile,filters);
    if(path.isEmpty())return;
    // The model is bounded to 10 MiB / 50,000 rows. Snapshot immutable payload
    // handles only; byte conversion and all filesystem work stay off the GUI.
    std::vector<DataRecord> records;records.reserve(std::size_t(proxy->rowCount()));
    for(int i=0;i<proxy->rowCount();++i){const auto* r=model->record(proxy->mapToSource(proxy->index(i,0)).row());if(r)records.push_back(*r);}
    const QJsonObject header{{"schemaVersion",1},{"scope","retained-filtered-display-samples"},{"encoding",enc},{"sampled",c->highSpeed()},{"uiOmitted",QString::number(model->omitted())},{"pipelineOmitted",QString::number(c->statistics().displayOmitted)}};
    sampleJob=std::make_shared<ExportJob>();sampleJob->output=path;sampleJob->total.store(records.size());const auto job=sampleJob;
    sampleExportButton->setEnabled(false);cancelSamples->show();cancelSamples->setEnabled(true);q->setProperty("sampleExportActive",true);
    if(!sampleWorker.submit([job,path,records=std::move(records),header,enc]{
        try {
            auto decodeText=[&](const QByteArray& raw)->QString{
                if(enc==QStringLiteral("GBK"))return decodeGbkBytes(QByteArrayView(raw));
                if(enc==QStringLiteral("Latin-1"))return QString::fromLatin1(raw);
                return QString::fromUtf8(raw);
            };
            auto csvEscape=[](QString s)->QString{
                s.replace(QLatin1Char('"'),QStringLiteral("\"\""));
                return QLatin1Char('"')+s+QLatin1Char('"');
            };
            const QString suffix=QFileInfo(path).suffix().toLower();
            QSaveFile file(path);if(!file.open(QIODevice::WriteOnly))job->error=file.errorString();else {
                auto write=[&](const QByteArray& bytes){if(job->cancel.load(std::memory_order_relaxed))return false;if(file.write(bytes)!=bytes.size()){job->error=file.errorString();return false;}return true;};
                bool ok=true;
                if(suffix==QStringLiteral("txt")){
                    for(std::size_t i=0;ok&&i<records.size();++i){
                        if(job->cancel.load(std::memory_order_relaxed)){ok=false;break;}
                        const auto& r=records[i];
                        const auto raw=recordBytes(r);
                        const QString stamp=QDateTime::fromMSecsSinceEpoch(qint64(r.timestampUs/1000)).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
                        const QString text=decodeText(raw);
                        QString line=QStringLiteral("[%1] [%2] [%3] (%4 B) %5")
                            .arg(stamp,recordDirection(r.direction),endpointText(r.peer))
                            .arg(raw.size())
                            .arg(text);
                        if(!line.endsWith(QLatin1Char('\n')))line+=QStringLiteral("\r\n");
                        ok=write(line.toUtf8());
                        job->processed.store(i+1,std::memory_order_relaxed);
                    }
                } else if(suffix==QStringLiteral("log")){
                    for(std::size_t i=0;ok&&i<records.size();++i){
                        if(job->cancel.load(std::memory_order_relaxed)){ok=false;break;}
                        const auto& r=records[i];
                        if(r.direction==Direction::System)continue;
                        ok=write(decodeText(recordBytes(r)).toUtf8());
                        job->processed.store(i+1,std::memory_order_relaxed);
                    }
                } else if(suffix==QStringLiteral("csv")){
                    ok=write("\xEF\xBB\xBF" + QStringLiteral("序号,时间,方向,协议,来源,字节数,文本内容,原始HEX\r\n").toUtf8());
                    for(std::size_t i=0;ok&&i<records.size();++i){
                        if(job->cancel.load(std::memory_order_relaxed)){ok=false;break;}
                        const auto& r=records[i];
                        const auto raw=recordBytes(r);
                        const QString stamp=QDateTime::fromMSecsSinceEpoch(qint64(r.timestampUs/1000)).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"));
                        const QString row=QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8\r\n")
                            .arg(r.sequence)
                            .arg(csvEscape(stamp),csvEscape(recordDirection(r.direction)),csvEscape(transportText(r.transport)),csvEscape(endpointText(r.peer)))
                            .arg(raw.size())
                            .arg(csvEscape(decodeText(raw)),csvEscape(hexBytes(raw)));
                        ok=write(row.toUtf8());
                        job->processed.store(i+1,std::memory_order_relaxed);
                    }
                } else {
                    auto prefix=QJsonDocument(header).toJson(QJsonDocument::Compact);prefix.chop(1);ok=write(prefix+",\"records\":[\n");
                    for(std::size_t i=0;ok&&i<records.size();++i){if(job->cancel.load(std::memory_order_relaxed)){ok=false;break;}const auto& r=records[i];const auto raw=recordBytes(r);const QJsonObject entry{{"sequence",QString::number(r.sequence)},{"timestampUs",QString::number(r.timestampUs)},{"connectionId",QString::number(r.connectionId)},{"direction",recordDirection(r.direction)},{"transport",transportText(r.transport)},{"peer",endpointText(r.peer)},{"length",qint64(raw.size())},{"text",decodeText(raw)},{"hex",hexBytes(raw)}};ok=write((i?QByteArray(",\n"):QByteArray())+QJsonDocument(entry).toJson(QJsonDocument::Compact));job->processed.store(i+1,std::memory_order_relaxed);}
                    if(ok)ok=write("\n]}\n");
                }
                if(ok&&!job->cancel.load(std::memory_order_relaxed)){job->success=file.commit();if(!job->success)job->error=file.errorString();}else file.cancelWriting();
            }
        } catch(const std::exception& e){job->error=QString::fromUtf8(e.what());}catch(...){job->error=QStringLiteral("样本导出遇到未知错误。");}job->complete();
    })){job->error=QStringLiteral("无法启动样本导出后台任务。");job->complete();}
}
void MainWindow::Impl::pollSamples() {
    if(!sampleJob||!sampleJob->finished.load(std::memory_order_acquire))return;
    const auto job=std::move(sampleJob);q->setProperty("sampleExportActive",false);sampleExportButton->setEnabled(true);cancelSamples->hide();
    if(job->success)q->statusBar()->showMessage(QStringLiteral("显示样本已导出：")+job->output,6000);
    else if(job->cancel.load(std::memory_order_relaxed))q->statusBar()->showMessage(QStringLiteral("样本导出已取消；原输出文件未覆盖。"),6000);
    else showError(QStringLiteral("样本导出失败：")+job->error);
}
void MainWindow::Impl::refreshCaptures(bool rescan) {
    auto* captureController=parkedController?parkedController:c;
    if(rescan)captureController->refreshCaptures(recordDirectory->text().trimmed());
    const auto captures=captureController->captures();QStringList signature;
    for(const auto& capture:captures)signature.push_back(QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9").arg(fromStd(capture.path)).arg(capture.startedUs).arg(capture.durationUs).arg(capture.bytes).arg(capture.records).arg(capture.complete).arg(fromStd(capture.error),fromStd(capture.transportSummary)).arg(capture.metadataAvailable));
    signature.push_back(QString::number(captureController->recording())+'|'+QString::number(bool(exportJob))+'|'+QString::number(bool(deleteJob)));
    if(captureSignature==signature)return;
    captureSignature=signature;
    const auto selected=captureList->currentItem()?captureList->currentItem()->data(Qt::UserRole).toString():QString();captureList->clear();
    int index=0;for(const auto& capture:captures){const auto path=fromStd(capture.path);const auto status=!capture.error.empty()?QStringLiteral("失败：")+fromStd(capture.error):capture.complete?QStringLiteral("完整结束"):captureController->recording()?QStringLiteral("记录中 / 待收尾"):QStringLiteral("未完成 / 收尾状态待确认");
        const auto protocol=capture.transportSummary.empty()?QStringLiteral("通信类型未知"):fromStd(capture.transportSummary);
        const auto start=capture.startedUs?QDateTime::fromMSecsSinceEpoch(qint64(capture.startedUs/1000)).toString("yyyy-MM-dd HH:mm:ss"):QStringLiteral("开始时间未知");
        const auto durationText=capture.metadataAvailable?QStringLiteral("%1 s").arg(double(capture.durationUs)/1e6,0,'f',3):QStringLiteral("时长未知");
        const auto summary=QStringLiteral("%1 · %2 · %3 · %4 · %5 条").arg(protocol,start,durationText,bytesLabel(double(capture.bytes))).arg(capture.records);
        const auto indexInfo=capture.metadataAvailable?QStringLiteral("记录 / 索引：二进制原始记录 + 有效元数据目录"):QStringLiteral("记录 / 索引：二进制文件；元数据目录缺失或无效");
        auto* item=new QListWidgetItem(QStringLiteral("%1\n%2\n%3 · %4\n%5").arg(QFileInfo(path).fileName(),summary,status,indexInfo,path),captureList);item->setData(Qt::UserRole,path);item->setSizeHint({300,110});item->setData(Qt::UserRole+10,true);item->setToolTip(item->text());
        auto* row=new QWidget;auto* layout=new QHBoxLayout(row);layout->setContentsMargins(16,12,16,12);layout->setSpacing(14);auto* badge=label(capture.transportSummary.empty()?QStringLiteral("RAW"):protocol.section(' ',0,0));badge->setFont(design::font(10,true));badge->setProperty("muted",true);badge->setFixedWidth(40);layout->addWidget(badge);auto* text=new QVBoxLayout;text->setSpacing(4);
        for(const auto& value:{QFileInfo(path).fileName(),summary,status+QStringLiteral(" · ")+indexInfo}){auto* line=label(value);line->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);line->setToolTip(value);line->setProperty("small",text->count()!=0);text->addWidget(line);}layout->addLayout(text,1);
        auto* exportRow=button(QStringLiteral("导出"),("captureRowExport"+QByteArray::number(index)).constData());exportRow->setProperty("textAction",true);exportRow->setEnabled(!exportJob);layout->addWidget(exportRow);
        QObject::connect(exportRow,&QPushButton::clicked,q,[this,path]{const auto output=QFileDialog::getSaveFileName(q,QStringLiteral("导出实际采集"),QFileInfo(path).completeBaseName()+".json","JSON (*.json);;Text (*.txt)");if(!output.isEmpty())beginCaptureExport(path,output);});
        auto* remove=button(QStringLiteral("删除"),("captureRowDelete"+QByteArray::number(index)).constData());remove->setProperty("textAction",true);remove->setEnabled(!captureController->recording()&&!deleteJob&&!exportJob);layout->addWidget(remove);QObject::connect(remove,&QPushButton::clicked,q,[this,path]{deleteCapture(path);});
        captureList->setItemWidget(item,row);if(path==selected)captureList->setCurrentItem(item);++index;
    }
}
void MainWindow::Impl::deleteCapture(const QString& path) {
    if(deleteJob||exportJob||c->recording()||(parkedController&&parkedController->recording()))return;
    QMessageBox dialog(QMessageBox::Question,QStringLiteral("删除采集文件"),QStringLiteral("删除原始采集与元数据目录？\n%1\n此操作无法撤销。").arg(path),QMessageBox::NoButton,q);auto* remove=dialog.addButton(QStringLiteral("删除"),QMessageBox::DestructiveRole);dialog.addButton(QStringLiteral("取消"),QMessageBox::RejectRole);dialog.exec();if(dialog.clickedButton()!=remove)return;
    deleteJob=std::make_shared<ExportJob>();deleteJob->output=path;const auto job=deleteJob;q->setProperty("captureDeleteActive",true);
    if(!deleteWorker.submit([job,path]{
        try{if(!job->cancel.load(std::memory_order_relaxed)){
            if(!QFile::remove(path))job->error=QStringLiteral("无法删除原始采集：")+path;
            else if(QFileInfo::exists(path+".meta.json")&&!QFile::remove(path+".meta.json"))job->error=QStringLiteral("原始采集已删除，元数据目录删除失败：")+path+".meta.json";
            else job->success=true;
        }}catch(...){job->error=QStringLiteral("删除采集时发生错误。");}job->complete();
    })){job->error=QStringLiteral("无法启动后台删除任务。");job->complete();}refreshCaptures();
}
void MainWindow::Impl::pollDelete() {
    if(!deleteJob||!deleteJob->finished.load(std::memory_order_acquire))return;
    const auto job=std::move(deleteJob);q->setProperty("captureDeleteActive",false);
    if(!job->error.isEmpty())showError(job->error);else if(job->success)q->statusBar()->showMessage(QStringLiteral("采集文件已删除。"),4000);refreshCaptures(true);
}

void MainWindow::Impl::beginCaptureExport(const QString& input,const QString& output) {
    exportStatus->show();cancelExport->show();exportProgress->show();
    if(exportJob){showError(QStringLiteral("已有导出任务，请等待完成或取消。"));return;}
    exportJob=std::make_shared<ExportJob>();exportJob->output=output;
    exportCaptureButton->setEnabled(false);openCaptureButton->setEnabled(false);cancelExport->setEnabled(true);
    exportProgress->setValue(0);exportStatus->setText(QStringLiteral("后台导出：")+QFileInfo(input).fileName());q->setProperty("captureExportActive",true);
    const auto job=exportJob;
    if(!exportWorker.submit([job,input,output]{
            try {
                job->success=exportCapture(input,output,&job->error,[job](std::uint64_t done,std::uint64_t total){job->processed.store(done,std::memory_order_relaxed);job->total.store(total,std::memory_order_relaxed);return !job->cancel.load(std::memory_order_relaxed);});
            } catch(const std::exception& e) { job->error=QString::fromUtf8(e.what()); }
            catch(...) { job->error=QStringLiteral("导出遇到未知错误。"); }
            job->complete();
    })){job->error=QStringLiteral("无法启动采集导出后台任务。");job->complete();}
}
void MainWindow::Impl::pollExport() {
    if(!exportJob)return;
    const auto done=exportJob->processed.load(std::memory_order_relaxed),total=exportJob->total.load(std::memory_order_relaxed);
    exportProgress->setValue(total?int(std::min(1000.0,double(done)*1000/double(total))):0);
    if(!exportJob->cancel.load(std::memory_order_relaxed))exportStatus->setText(QStringLiteral("后台导出 %1 / %2 · 一个任务，接收和 UI 继续").arg(bytesLabel(double(done)),total?bytesLabel(double(total)):QStringLiteral("未知")));
    if(!exportJob->finished.load(std::memory_order_acquire))return;
    const auto job=std::move(exportJob);q->setProperty("captureExportActive",false);exportCaptureButton->setEnabled(true);openCaptureButton->setEnabled(true);cancelExport->setEnabled(false);
    if(job->success){exportProgress->setValue(1000);exportStatus->setText(QStringLiteral("实际采集已导出：")+job->output);}
    else if(job->cancel.load(std::memory_order_relaxed)){exportStatus->setText(QStringLiteral("已取消导出；原输出文件未覆盖。"));}
    else {exportStatus->setText(QStringLiteral("导出失败：")+job->error);showError(job->error);}
}

void MainWindow::Impl::bindModelSignals(RecordModel* m) {
    if(!m)return;
    QObject::connect(m,&QAbstractItemModel::modelReset,q,[this,m]{if(m==model){table->clearSelection();table->setCurrentIndex({});inspect();}});
    QObject::connect(m,&QAbstractItemModel::rowsRemoved,q,[this,m]{if(m==model)inspect();});
    QObject::connect(m,&QAbstractItemModel::layoutChanged,q,[this,m]{if(m==model)inspect();});
}

void MainWindow::Impl::startCurrentProfileSession(const ConnectionConfig& cfg) {
    if(parkedController)activateProfile(profileIndex);
    c->setAutoReplyRules(autoReplyRules);
    c->setAutoReplyEnabled(autoReplyMasterCheck&&autoReplyMasterCheck->isChecked());
    c->start(cfg);
    refreshSessionTabs();
    if(bridgePage)bridgePage->refreshEndpoints();
}

void MainWindow::Impl::initPrimarySessionTab() {
    sessionTabs.clear();
    auto* doc = new QTextDocument(q);
    doc->setDocumentLayout(new QPlainTextDocumentLayout(doc));
    doc->setDefaultFont(fixedFont());
    doc->setMaximumBlockCount(10000);
    streamView->setDocument(doc);
    SessionTabState tab;
    tab.c = c;
    tab.profileIndex = profileIndex;
    tab.model = model;
    tab.streamDoc = doc;
    sessionTabs.push_back(std::move(tab));
    currentSessionTab = 0;
    {
        const QSignalBlocker block(sessionTabBar);
        while(sessionTabBar->count()>0)sessionTabBar->removeTab(0);
        sessionTabBar->addTab(fromStd(profiles[profileIndex].name));
        sessionTabBar->setTabsClosable(false);
    }
    saveCurrentTabState();
    refreshSessionTabs();
}

void MainWindow::Impl::saveCurrentTabState() {
    if(currentSessionTab<0||currentSessionTab>=int(sessionTabs.size()))return;
    ConnectionConfig cfg; QString err;
    if(profileIndex>=0&&profileIndex<profiles.size()&&readConfig(&cfg,&err))profiles[profileIndex]=cfg;
    auto& tab = sessionTabs[std::size_t(currentSessionTab)];
    tab.c = c;
    tab.parkedController = parkedController;
    tab.browseController = browseController;
    tab.profileIndex = profileIndex;
    tab.parkedProfile = parkedProfile;
    tab.model = model;
    tab.parkedModel = parkedModel;
    tab.streamDoc = streamView ? streamView->document() : nullptr;
    tab.parkedDocument = parkedDocument;
    tab.lastDisplaySequence = lastDisplaySequence;
    tab.streamOmittedCharacters = streamOmittedCharacters;
    tab.parkedOrdinal = parkedOrdinal;
    tab.parkedOmitted = parkedOmitted;
    tab.parkedError = parkedError;
    tab.bannerText = (banner && banner->isVisible()) ? banner->text() : QString();
    tab.textFormatIdx = textFormat ? textFormat->currentIndex() : 0;
    tab.parkedTextFormat = parkedTextFormat;
    tab.composer.input = sendInput ? sendInput->toPlainText() : QString();
    tab.composer.hex = !sendFormat || sendFormat->currentIndex()==0;
    tab.composer.encoding = encoding ? encoding->currentText() : QStringLiteral("UTF-8");
    tab.composer.eol = eol ? eol->currentData().toString() : QStringLiteral("none");
    tab.composer.checksum = checksumCombo ? checksumCombo->currentData().toString() : QStringLiteral("none");
    tab.composer.periodic = periodic && periodic->isChecked();
    tab.composer.intervalMs = interval ? interval->value() : 1000;
    tab.composer.count = count ? count->value() : 10;
    tab.parkedComposer = parkedComposer;
    tab.recordDir = recordDirectory ? recordDirectory->text() : QString();
    tab.recRot = rotation ? rotation->value() : 1024;
    tab.recDur = duration ? duration->value() : 0;
    tab.recQueue = recordQueue ? recordQueue->value() : 128;
    tab.parkedRecordDirectory = parkedRecordDirectory;
    tab.parkedRotation = parkedRotation;
    tab.parkedDuration = parkedDuration;
    tab.parkedRecordQueue = parkedRecordQueue;
}

void MainWindow::Impl::loadTabState(int index) {
    if(index<0||index>=int(sessionTabs.size())||index==currentSessionTab)return;
    saveCurrentTabState();
    loading = true;
    currentSessionTab = index;
    auto& tab = sessionTabs[std::size_t(index)];
    c = tab.c;
    parkedController = tab.parkedController;
    browseController = tab.browseController;
    profileIndex = std::clamp(tab.profileIndex, 0, int(profiles.size())-1);
    parkedProfile = tab.parkedProfile;
    model = tab.model;
    parkedModel = tab.parkedModel;
    parkedDocument = tab.parkedDocument;
    lastDisplaySequence = tab.lastDisplaySequence;
    streamOmittedCharacters = tab.streamOmittedCharacters;
    parkedOrdinal = tab.parkedOrdinal;
    parkedOmitted = tab.parkedOmitted;
    parkedError = tab.parkedError;
    parkedTextFormat = tab.parkedTextFormat;
    parkedComposer = tab.parkedComposer;
    parkedRecordDirectory = tab.parkedRecordDirectory;
    parkedRotation = tab.parkedRotation;
    parkedDuration = tab.parkedDuration;
    parkedRecordQueue = tab.parkedRecordQueue;

    model->setText(displayFormat->currentIndex()==1);
    model->setTextEncoding(receiveEncoding->currentText());
    model->setPureStream(pureStream->isChecked());
    proxy->setSourceModel(model);
    if(tab.streamDoc){
        tab.streamDoc->setDefaultFont(fixedFont());
        streamView->setDocument(tab.streamDoc);
    }
    textFormat->setCurrentIndex(tab.textFormatIdx);
    sendFormat->setCurrentIndex(tab.composer.hex?0:1);
    encoding->setCurrentText(tab.composer.encoding);
    selectEol(eol, tab.composer.eol);
    selectData(checksumCombo, tab.composer.checksum);
    sendInput->setPlainText(tab.composer.input);
    periodic->setChecked(tab.composer.periodic);
    interval->setValue(tab.composer.intervalMs);
    count->setValue(tab.composer.count);
    recordDirectory->setText(tab.recordDir);
    rotation->setValue(tab.recRot);
    duration->setValue(tab.recDur);
    recordQueue->setValue(tab.recQueue);
    banner->setText(tab.bannerText);
    banner->setVisible(!tab.bannerText.isEmpty());
    {const QSignalBlocker block(sessionTabBar);sessionTabBar->setCurrentIndex(index);}
    loading = false;
    trend->clear();
    refreshProfiles();
    applyConfig(profiles[profileIndex]);
    recolorText();
    inspect();
    updateState();
    snapshot(true);
}

void MainWindow::Impl::addSessionTab(int preferredProfile) {
    if(sessionTabs.size() >= 8) {
        showError(QStringLiteral("最多同时开启 8 个并发通信会话标签。"));
        return;
    }
    saveCurrentTabState();
    int chosen = preferredProfile;
    if(chosen < 0 || chosen >= profiles.size()) {
        chosen = 0;
        for(int p = 0; p < profiles.size(); ++p) {
            bool used = false;
            for(const auto& t : sessionTabs) if(t.profileIndex == p || t.parkedProfile == p) { used = true; break; }
            if(!used) { chosen = p; break; }
        }
    }
    SessionTabState tab;
    tab.ownedBase = std::make_shared<SessionController>();
    tab.c = tab.ownedBase.get();
    connectController(tab.c);
    tab.c->setAutoReplyRules(autoReplyRules);
    tab.c->setAutoReplyEnabled(autoReplyMasterCheck && autoReplyMasterCheck->isChecked());
    tab.c->selectConfiguration(profiles[chosen]);
    tab.profileIndex = chosen;
    tab.model = new RecordModel(q);
    bindModelSignals(tab.model);
    tab.model->setText(displayFormat->currentIndex()==1);
    tab.model->setTextEncoding(receiveEncoding->currentText());
    tab.model->setPureStream(pureStream->isChecked());
    tab.model->setStreamFormat(textFormat->currentIndex());
    tab.streamDoc = new QTextDocument(q);
    tab.streamDoc->setDocumentLayout(new QPlainTextDocumentLayout(tab.streamDoc));
    tab.streamDoc->setDefaultFont(fixedFont());
    tab.streamDoc->setMaximumBlockCount(10000);
    tab.recordDir = recordDirectory->text();
    tab.recRot = rotation->value();
    tab.recDur = duration->value();
    tab.recQueue = recordQueue->value();
    const int newIdx = int(sessionTabs.size());
    sessionTabs.push_back(std::move(tab));
    {
        const QSignalBlocker block(sessionTabBar);
        sessionTabBar->addTab(fromStd(profiles[chosen].name));
        sessionTabBar->setTabsClosable(sessionTabs.size() > 1);
    }
    loadTabState(newIdx);
}

void MainWindow::Impl::closeSessionTab(int index) {
    if(sessionTabs.size() <= 1 || index < 0 || index >= int(sessionTabs.size())) return;
    saveCurrentTabState();
    auto& closing = sessionTabs[std::size_t(index)];
    auto* ctrlA = closing.c;
    auto* ctrlB = closing.parkedController;
    if(workflowPage && workflowPage->runner()->active() &&
       (workflowPage->runner()->usesSession(ctrlA) || (ctrlB && workflowPage->runner()->usesSession(ctrlB)))) {
        showError(QStringLiteral("工作流正在借用该会话标签，请先停止工作流再关闭。"));
        return;
    }
    if(closing.c == rootController || closing.parkedController == rootController || closing.browseController == rootController) {
        showError(QStringLiteral("主默认会话标签不可关闭；可断开连接或关闭新建的扩展会话标签。"));
        return;
    }
    if(closing.parkedController) { closing.parkedController->stopPeriodic(); closing.parkedController->stopRecording(); closing.parkedController->stop(); }
    if(closing.c) { closing.c->stopPeriodic(); closing.c->stopRecording(); closing.c->stop(); }
    const int targetIdx = (index == currentSessionTab) ? std::max(0, index - 1)
                        : (index < currentSessionTab ? currentSessionTab - 1 : currentSessionTab);
    if(index == currentSessionTab) {
        // Switch away before deleting models/documents owned by the closing tab.
        const int fallback = index == 0 ? 1 : index - 1;
        loadTabState(fallback);
    }
    auto removed = std::move(sessionTabs[std::size_t(index)]);
    sessionTabs.erase(sessionTabs.begin() + index);
    currentSessionTab = targetIdx;
    delete removed.model;
    delete removed.parkedModel;
    delete removed.streamDoc;
    delete removed.parkedDocument;
    delete removed.browseController;
    {
        const QSignalBlocker block(sessionTabBar);
        sessionTabBar->removeTab(index);
        sessionTabBar->setCurrentIndex(currentSessionTab);
        sessionTabBar->setTabsClosable(sessionTabs.size() > 1);
    }
    refreshSessionTabs();
    if(bridgePage)bridgePage->refreshEndpoints();
    updateState();
}

void MainWindow::Impl::refreshSessionTabs() {
    if(!sessionTabBar || sessionTabs.empty()) return;
    for(int i = 0; i < int(sessionTabs.size()); ++i) {
        SessionController* activeCtrl = (i == currentSessionTab)
            ? (parkedController ? parkedController : c)
            : (sessionTabs[std::size_t(i)].parkedController ? sessionTabs[std::size_t(i)].parkedController : sessionTabs[std::size_t(i)].c);
        const int profIdx = (i == currentSessionTab)
            ? (parkedController ? parkedProfile : profileIndex)
            : (sessionTabs[std::size_t(i)].parkedController ? sessionTabs[std::size_t(i)].parkedProfile : sessionTabs[std::size_t(i)].profileIndex);
        const QString baseName = (profIdx >= 0 && profIdx < profiles.size())
            ? fromStd(profiles[profIdx].name) : QStringLiteral("会话 %1").arg(i + 1);
        const bool isConn = activeCtrl && activeCtrl->connected();
        const bool isPending = activeCtrl && activeCtrl->connecting();
        const QString titleText = isConn ? QStringLiteral("● %1").arg(baseName)
                                : isPending ? QStringLiteral("◐ %1").arg(baseName)
                                : baseName;
        if(i < sessionTabBar->count() && sessionTabBar->tabText(i) != titleText)
            sessionTabBar->setTabText(i, titleText);
    }
    // Hide close button on Tab 0 (rootController anchor tab) when multiple tabs are open.
    if(sessionTabBar->count() > 0 && sessionTabs.size() > 1) {
        if(auto* btn = sessionTabBar->tabButton(0, QTabBar::RightSide)) btn->hide();
    }
}

void MainWindow::Impl::pumpBackgroundTabs() {
    for(int i = 0; i < int(sessionTabs.size()); ++i) {
        if(i == currentSessionTab) continue;
        auto& tab = sessionTabs[std::size_t(i)];
        if(!tab.c || !tab.model || tab.c->displayPaused()) continue;
        auto recs = tab.c->takeDisplayRecords();
        if(recs.empty()) continue;
        std::vector<DataRecord> contiguous;
        std::deque<RecordModel::TextSegment> text;
        auto flush = [&] {
            if(!contiguous.empty()) {
                tab.model->append(contiguous, tab.c->highSpeed());
                auto segs = tab.model->takeStreamSegments();
                for(auto& s : segs) text.push_back(std::move(s));
                contiguous.clear();
            }
        };
        for(const auto& r : recs) {
            if(tab.lastDisplaySequence && r.sequence != tab.lastDisplaySequence + 1) {
                flush();
                tab.model->resetDecoders();
            }
            contiguous.push_back(r);
            tab.lastDisplaySequence = r.sequence;
        }
        flush();
        if(!text.empty() && !tab.c->highSpeed() && tab.streamDoc) {
            for(const auto& seg : text) {
                QTextCursor cur(tab.streamDoc);
                cur.movePosition(QTextCursor::End);
                QTextCharFormat fmt;
                fmt.setForeground(textInk(seg.direction));
                fmt.setBackground(textFill(seg.direction));
                fmt.setFontWeight(QFont::Medium);
                fmt.setProperty(QTextFormat::UserProperty, int(seg.direction));
                cur.insertText(seg.text, fmt);
            }
        }
    }
}

QVector<QPair<QString, SessionController*>> MainWindow::Impl::collectActiveSessions() {
    QVector<QPair<QString, SessionController*>> out;
    auto pushIfActive = [&](SessionController* ctrl, int tabNum) {
        if(!ctrl || !ctrl->connected()) return;
        for(const auto& existing : out) if(existing.second == ctrl) return;
        const auto cfg = ctrl->config();
        const QString ep = cfg.kind == TransportKind::Serial ? fromStd(cfg.serialPort)
                         : cfg.kind == TransportKind::TcpClient ? endpointText({cfg.remoteAddress, cfg.remotePort})
                         : endpointText(ctrl->localEndpoint());
        out.push_back({QStringLiteral("[标签%1] %2 · %3").arg(tabNum + 1).arg(fromStd(cfg.name), ep), ctrl});
    };
    if(sessionTabs.empty()) {
        pushIfActive(parkedController ? parkedController : c, 0);
        return out;
    }
    for(int i = 0; i < int(sessionTabs.size()); ++i) {
        if(i == currentSessionTab) {
            pushIfActive(c, i);
            pushIfActive(parkedController, i);
        } else {
            pushIfActive(sessionTabs[std::size_t(i)].c, i);
            pushIfActive(sessionTabs[std::size_t(i)].parkedController, i);
        }
    }
    return out;
}

void MainWindow::Impl::refreshProjectSelector() {
    if(!projectSelector)return;
    const QSignalBlocker block(projectSelector);
    projectSelector->clear();
    const QString curId=activeWorkspaceProjectId();
    const auto projects=listWorkspaceProjects();
    int activeIdx=0;
    for(int i=0;i<projects.size();++i){
        projectSelector->addItem(projects[i].name,projects[i].id);
        const auto st=inspectWorkspaceProjectStats(projects[i].id);
        const QString tip=QStringLiteral("%1%2\n方案 %3 个 · 会话标签 %4 个 · 指令 %5 条 · 流程 %6 条%7")
            .arg(projects[i].name,
                 projects[i].description.isEmpty()?QString():(QStringLiteral(" — ")+projects[i].description))
            .arg(st.profileCount).arg(st.tabCount).arg(st.commandCount).arg(st.workflowCount)
            .arg(st.primarySummary.isEmpty()?QString():(QStringLiteral("\n通道：")+st.primarySummary));
        projectSelector->setItemData(i,tip,Qt::ToolTipRole);
        if(projects[i].id==curId)activeIdx=i;
    }
    projectSelector->setCurrentIndex(activeIdx);
    if(deleteProjectAction)deleteProjectAction->setEnabled(curId!=QStringLiteral("default"));
    const auto curProj=activeWorkspaceProject();
    q->setWindowTitle(curId==QStringLiteral("default")
        ? QStringLiteral("PortBridge · 通信调试工作台")
        : QStringLiteral("PortBridge · [%1] 通信调试工作台").arg(curProj.name));
}

LiveWorkspaceStateInput MainWindow::Impl::buildLiveWorkspaceStateInput() {
    LiveWorkspaceStateInput out;
    ConnectionConfig cfg;
    QString err;
    if(profileIndex>=0&&profileIndex<profiles.size()&&readConfig(&cfg,&err))
        profiles[profileIndex]=cfg;
    out.profiles=profiles;
    out.commands=commands;
    out.autoReplyRules=autoReplyRules;
    out.parserRules=parserRules;
    out.workbench=captureWorkbenchSnapshot();
    out.projectVariables=activeWorkspaceProject().projectVariables;

    const QString curCanvasPath=workflowPage?workflowPage->currentWorkflowFilePath():QString();
    const QString curCanonical=curCanvasPath.isEmpty()?QString():QFileInfo(curCanvasPath).canonicalFilePath();
    bool canvasIncluded=false;
    for(const auto& entry:listSavedWorkflows()){
        if(!curCanonical.isEmpty()&&QFileInfo(entry.path).canonicalFilePath()==curCanonical&&workflowPage){
            out.workflows.push_back(workflowPage->document());
            canvasIncluded=true;
            continue;
        }
        QFile f(entry.path);
        if(f.open(QIODevice::ReadOnly)){
            WorkflowDocument doc;
            QString wfErr;
            if(WorkflowDocument::fromJson(QJsonDocument::fromJson(f.readAll()).object(),&doc,&wfErr))
                out.workflows.push_back(doc);
        }
    }
    if(!canvasIncluded&&workflowPage&&!workflowPage->document().nodes.isEmpty()){
        out.workflows.push_back(workflowPage->document());
    }
    return out;
}

WorkbenchStateSnapshot MainWindow::Impl::captureWorkbenchSnapshot() {
    saveCurrentTabState();
    WorkbenchStateSnapshot snap;
    snap.valid=true;
    snap.activeProfileIndex=profileIndex;
    snap.activeTabIndex=currentSessionTab;
    snap.receiveEncoding=receiveEncoding?receiveEncoding->currentText():QStringLiteral("UTF-8");
    snap.displayFormat=displayFormat?displayFormat->currentIndex():0;
    snap.pureStream=pureStream&&pureStream->isChecked();
    snap.autoScroll=!autoScroll||autoScroll->isChecked();
    snap.highSpeed=high&&high->isChecked();
    snap.autoReplyEnabled=autoReplyMasterCheck&&autoReplyMasterCheck->isChecked();
    if(workflowPage&&!workflowPage->currentWorkflowFilePath().isEmpty())
        snap.activeWorkflowFile=QFileInfo(workflowPage->currentWorkflowFilePath()).fileName();
    else
        snap.activeWorkflowFile=activeWorkspaceProject().activeWorkflowFile;

    for(const auto& tab:sessionTabs){
        WorkbenchTabSnapshot ts;
        ts.profileIndex=tab.parkedController?tab.parkedProfile:tab.profileIndex;
        ts.textFormatIdx=tab.textFormatIdx;
        ts.hex=tab.composer.hex;
        ts.encoding=tab.composer.encoding;
        ts.eol=tab.composer.eol;
        ts.checksum=tab.composer.checksum;
        ts.input=tab.composer.input;
        ts.periodic=tab.composer.periodic;
        ts.intervalMs=tab.composer.intervalMs;
        ts.count=tab.composer.count;
        ts.recordDir=tab.recordDir;
        ts.recRot=tab.recRot;
        ts.recDur=tab.recDur;
        ts.recQueue=tab.recQueue;
        snap.tabs.push_back(ts);
    }
    return snap;
}

void MainWindow::Impl::applyWorkbenchSnapshot(const WorkbenchStateSnapshot& snap) {
    if(profiles.isEmpty())return;
    for(auto& tab:sessionTabs){
        if(tab.parkedController){tab.parkedController->stopPeriodic();tab.parkedController->stopRecording();tab.parkedController->stop();}
        if(tab.c){tab.c->stopPeriodic();tab.c->stopRecording();tab.c->stop();}
    }
    if(parkedController){parkedController->stopPeriodic();parkedController->stopRecording();parkedController->stop();}
    rootController->stopPeriodic();rootController->stopRecording();rootController->stop();

    auto* freshModel=new RecordModel(q);
    bindModelSignals(freshModel);
    auto* freshDoc=new QTextDocument(q);
    freshDoc->setDocumentLayout(new QPlainTextDocumentLayout(freshDoc));
    freshDoc->setDefaultFont(fixedFont());
    freshDoc->setMaximumBlockCount(10000);

    proxy->setSourceModel(freshModel);
    streamView->setDocument(freshDoc);

    QVector<QObject*> garbage;
    auto markDelete=[&](QObject* obj){
        if(obj&&obj!=rootController&&obj!=freshModel&&obj!=freshDoc&&!garbage.contains(obj))
            garbage.push_back(obj);
    };
    markDelete(model);
    markDelete(parkedModel);
    markDelete(parkedDocument);
    markDelete(browseController);
    for(auto& tab:sessionTabs){
        markDelete(tab.model);
        markDelete(tab.parkedModel);
        markDelete(tab.streamDoc);
        markDelete(tab.parkedDocument);
        markDelete(tab.browseController);
    }
    sessionTabs.clear();
    for(auto* obj:garbage)delete obj;

    c=rootController;
    parkedController=nullptr;
    browseController=nullptr;
    parkedProfile=-1;
    parkedModel=nullptr;
    parkedDocument=nullptr;
    model=freshModel;
    lastDisplaySequence=0;
    streamOmittedCharacters=0;
    inspectedOrdinal=0;
    emptyInspectorRendered=false;

    loading=true;
    displayFormat->setCurrentIndex(snap.displayFormat==1?1:0);
    receiveEncoding->setCurrentText(snap.receiveEncoding);
    pureStream->setChecked(snap.pureStream);
    autoScroll->setChecked(snap.autoScroll);
    high->setChecked(snap.highSpeed);
    rootController->setHighSpeed(snap.highSpeed);
    if(autoReplyMasterCheck)autoReplyMasterCheck->setChecked(snap.autoReplyEnabled);
    model->setText(displayFormat->currentIndex()==1);
    model->setTextEncoding(receiveEncoding->currentText());
    model->setPureStream(pureStream->isChecked());

    const QString defaultCapDir=QDir(workspaceProjectDirectory(activeWorkspaceProjectId())).filePath(QStringLiteral("captures"));
    WorkbenchTabSnapshot t0;
    if(!snap.tabs.isEmpty())t0=snap.tabs.front();
    else t0.profileIndex=snap.activeProfileIndex;

    profileIndex=std::clamp(t0.profileIndex,0,int(profiles.size())-1);
    rootController->selectConfiguration(profiles[profileIndex]);
    textFormat->setCurrentIndex(std::clamp(t0.textFormatIdx,0,std::max(0,textFormat->count()-1)));
    model->setStreamFormat(textFormat->currentIndex());
    sendFormat->setCurrentIndex(t0.hex?0:1);
    encoding->setCurrentText(t0.encoding);
    selectEol(eol,t0.eol);
    selectData(checksumCombo,t0.checksum);
    sendInput->setPlainText(t0.input);
    periodic->setChecked(t0.periodic);
    interval->setValue(std::clamp(t0.intervalMs,interval->minimum(),interval->maximum()));
    count->setValue(std::clamp(t0.count,count->minimum(),count->maximum()));
    recordDirectory->setText(t0.recordDir.isEmpty()?defaultCapDir:t0.recordDir);
    rotation->setValue(std::clamp(t0.recRot,rotation->minimum(),rotation->maximum()));
    duration->setValue(std::clamp(t0.recDur,duration->minimum(),duration->maximum()));
    recordQueue->setValue(std::clamp(t0.recQueue,recordQueue->minimum(),recordQueue->maximum()));

    SessionTabState tab0;
    tab0.c=rootController;
    tab0.profileIndex=profileIndex;
    tab0.model=freshModel;
    tab0.streamDoc=freshDoc;
    sessionTabs.push_back(std::move(tab0));
    currentSessionTab=0;
    {
        const QSignalBlocker block(sessionTabBar);
        while(sessionTabBar->count()>0)sessionTabBar->removeTab(0);
        sessionTabBar->addTab(fromStd(profiles[profileIndex].name));
        sessionTabBar->setTabsClosable(false);
    }
    loading=false;
    applyConfig(profiles[profileIndex]);
    saveCurrentTabState();

    const int maxTabs=std::min<int>(snap.tabs.size(),8);
    for(int k=1;k<maxTabs;++k){
        const auto& tk=snap.tabs[k];
        addSessionTab(std::clamp(tk.profileIndex,0,int(profiles.size())-1));
        loading=true;
        textFormat->setCurrentIndex(std::clamp(tk.textFormatIdx,0,std::max(0,textFormat->count()-1)));
        model->setStreamFormat(textFormat->currentIndex());
        sendFormat->setCurrentIndex(tk.hex?0:1);
        encoding->setCurrentText(tk.encoding);
        selectEol(eol,tk.eol);
        selectData(checksumCombo,tk.checksum);
        sendInput->setPlainText(tk.input);
        periodic->setChecked(tk.periodic);
        interval->setValue(std::clamp(tk.intervalMs,interval->minimum(),interval->maximum()));
        count->setValue(std::clamp(tk.count,count->minimum(),count->maximum()));
        recordDirectory->setText(tk.recordDir.isEmpty()?defaultCapDir:tk.recordDir);
        rotation->setValue(std::clamp(tk.recRot,rotation->minimum(),rotation->maximum()));
        duration->setValue(std::clamp(tk.recDur,duration->minimum(),duration->maximum()));
        recordQueue->setValue(std::clamp(tk.recQueue,recordQueue->minimum(),recordQueue->maximum()));
        loading=false;
        saveCurrentTabState();
    }

    const int activeTab=std::clamp(snap.activeTabIndex,0,int(sessionTabs.size())-1);
    if(currentSessionTab!=activeTab)loadTabState(activeTab);
    else{
        banner->clear();banner->hide();
        trend->clear();
        refreshProfiles();
        applyConfig(profiles[profileIndex]);
        refreshSessionTabs();
        recolorText();
        inspect();
        updateState();
        snapshot(true);
    }
    syncAutoReplyToControllers();
}

bool MainWindow::Impl::switchToProject(const QString& targetProjectId, bool confirmActive) {
    if(targetProjectId.isEmpty())return false;
    const QString prevId=activeWorkspaceProjectId();
    const bool sameId=(targetProjectId==prevId);

    // 1) Validate target project exists AND all existing target assets are intact BEFORE touching live activities or disk state.
    if(!sameId){
        QString targetErr;
        if(!validateWorkspaceProjectAssets(targetProjectId,&targetErr)){
            showError(QStringLiteral("切换工程中止：%1；当前工程与活动连接已保留。").arg(targetErr));
            refreshProjectSelector();
            return false;
        }
    }

    const bool anyLive=!collectActiveSessions().isEmpty()||activityController()->connecting()||
                       (bridgePage&&bridgePage->active())||workflowOwnsUi()||
                       (fileTransfer&&fileTransfer->active())||(modbusPage&&modbusPage->connected())||(mqttPage&&mqttPage->connected())||
                       (httpPage&&(httpPage->session()->active()||httpPage->backendApiSession()->active()||httpPage->authenticationSession()->active()))||
                       (webSocketPage&&webSocketPage->session()->active());
    if(!sameId&&confirmActive&&anyLive){
        QMessageBox confirm(q);confirm.setObjectName("switchProjectConfirmation");
        confirm.setWindowTitle(QStringLiteral("切换联调工程"));
        confirm.setText(QStringLiteral("切换联调工程将断开当前工程的活动连接，并自动保存当前工作台配置与流程进度。是否继续？"));
        auto* proceed=confirm.addButton(QStringLiteral("保存并切换工程"),QMessageBox::AcceptRole);
        auto* stay=confirm.addButton(QStringLiteral("留在当前工程"),QMessageBox::RejectRole);
        confirm.setDefaultButton(stay);confirm.exec();
        if(confirm.clickedButton()!=proceed){refreshProjectSelector();return false;}
    }

    // 2) Save all dirty assets of the current project BEFORE stopping bridge/sessions/workflow.
    //    If any asset save fails, abort switch and keep current project & live activities intact.
    if(!sameId){
        if(workflowPage&&workflowPage->isDirty()){
            if(!workflowPage->currentWorkflowFilePath().isEmpty()){
                QString wfErr;
                if(!workflowPage->saveFile(workflowPage->currentWorkflowFilePath(),&wfErr)){
                    showError(QStringLiteral("切换工程中止：保存工作流文件失败（%1）；当前工程与活动连接已保留。").arg(wfErr));
                    refreshProjectSelector();
                    return false;
                }
            }else if(workflowPage->document().toJson()!=initialWorkflowDocument){
                if(confirmActive&&!workflowPage->confirmLeave()){refreshProjectSelector();return false;}
            }
        }

        QString saveErr;
        ConnectionConfig cfg;
        if(profileIndex>=0&&profileIndex<profiles.size()&&readConfig(&cfg,&saveErr))profiles[profileIndex]=cfg;
        auto failSave=[&](const QString& assetName,const QString& reason){
            showError(QStringLiteral("切换工程中止：保存资产 %1 失败（%2）；当前工程与活动连接已保留。").arg(assetName,reason));
            refreshProjectSelector();
            return false;
        };
        if(!corruptedAssets.contains(QStringLiteral("profiles.json"))&&!saveProfiles(profiles,&saveErr))return failSave(QStringLiteral("profiles.json"),saveErr);
        if(!corruptedAssets.contains(QStringLiteral("commands.json"))&&!saveCommands(commands,&saveErr))return failSave(QStringLiteral("commands.json"),saveErr);
        if(!corruptedAssets.contains(QStringLiteral("autoreply.json"))&&!saveAutoReplyRules(autoReplyRules,&saveErr))return failSave(QStringLiteral("autoreply.json"),saveErr);
        if(!corruptedAssets.contains(QStringLiteral("parser-rules.json"))&&!saveProtocolParserRules(parserRules,&saveErr))return failSave(QStringLiteral("parser-rules.json"),saveErr);
        const auto prevSnap=captureWorkbenchSnapshot();
        if(!saveProjectWorkbenchState(prevSnap,prevId,&saveErr))return failSave(QStringLiteral("workbench.json"),saveErr);
        if(!prevSnap.activeWorkflowFile.isEmpty()){
            auto prevMeta=activeWorkspaceProject();
            prevMeta.activeWorkflowFile=prevSnap.activeWorkflowFile;
            if(!updateWorkspaceProjectMeta(prevMeta,&saveErr))
                return failSave(QStringLiteral("workspace_projects.json"),saveErr);
        }
    }

    // 3) Only after all saves succeeded, stop active bridge/batch/HTTP/WS/workflow and switch.
    cancelReplayJob();
    if(fileTransfer)fileTransfer->cancel();
    if(modbusPage)modbusPage->stopAll();
    if(mqttPage)mqttPage->stopAll();
    if(bridgePage)bridgePage->stopBridge();
    stopBatchSend();
    analysisPipeline.detach();
    if(waveformPlot)waveformPlot->clearPlot();
    if(httpPage){httpPage->session()->cancel();httpPage->backendApiSession()->cancel();httpPage->authenticationSession()->cancel();}
    if(webSocketPage)webSocketPage->session()->cancel();
    if(workflowPage)workflowPage->runner()->stop();

    QString switchErr;
    if(!setActiveWorkspaceProject(targetProjectId,&switchErr)){
        showError(switchErr);
        refreshProjectSelector();
        return false;
    }

    corruptedAssets.clear();
    QStringList loadErrors;
    QString loadErr;
    profiles=loadProfiles(&loadErr);
    if(!loadErr.isEmpty()){corruptedAssets.insert(QStringLiteral("profiles.json"));loadErrors<<QStringLiteral("profiles.json: %1").arg(loadErr);}
    if(profiles.isEmpty()){
        for(auto kind:{TransportKind::Udp,TransportKind::Serial,TransportKind::TcpClient,TransportKind::TcpServer}){
            ConnectionConfig cfg;cfg.kind=kind;cfg.name=toStd(transportText(kind)+QStringLiteral(" 调试"));
            cfg.localAddress=kind==TransportKind::TcpClient?"0.0.0.0":"127.0.0.1";
            if(kind==TransportKind::TcpClient){cfg.localPort=0;cfg.remotePort=9000;}
            profiles.push_back(cfg);
        }
    }
    loadErr.clear(); commands=loadCommands(&loadErr);
    if(!loadErr.isEmpty()){corruptedAssets.insert(QStringLiteral("commands.json"));loadErrors<<QStringLiteral("commands.json: %1").arg(loadErr);}
    loadErr.clear(); autoReplyRules=loadAutoReplyRules(&loadErr);
    if(!loadErr.isEmpty()){corruptedAssets.insert(QStringLiteral("autoreply.json"));loadErrors<<QStringLiteral("autoreply.json: %1").arg(loadErr);}
    loadErr.clear(); parserRules=loadProtocolParserRules(&loadErr);
    if(!loadErr.isEmpty()){corruptedAssets.insert(QStringLiteral("parser-rules.json"));loadErrors<<QStringLiteral("parser-rules.json: %1").arg(loadErr);}
    if(!loadErrors.isEmpty())showError(QStringLiteral("目标工程部分资产加载异常（已开启防覆盖保护）：%1").arg(loadErrors.join(QStringLiteral("；"))));

    WorkbenchStateSnapshot targetSnap=loadProjectWorkbenchState(targetProjectId);
    if(!targetSnap.valid){
        targetSnap.valid=true;
        targetSnap.activeProfileIndex=0;
        targetSnap.activeTabIndex=0;
        WorkbenchTabSnapshot defaultTab;
        defaultTab.profileIndex=0;
        defaultTab.recordDir=QDir(workspaceProjectDirectory(targetProjectId)).filePath(QStringLiteral("captures"));
        targetSnap.tabs.push_back(defaultTab);
    }

    applyWorkbenchSnapshot(targetSnap);
    refreshProfiles();
    refreshCommands();
    refreshAutoReplyRules();
    refreshParserRules();
    clearParserLiveBoard();
    refreshCaptures(true);
    updateStorage();
    refreshProjectSelector();
    if(bridgePage)bridgePage->refreshEndpoints();
    if(workflowPage){
        workflowPage->refreshProjectContext(true);
        initialWorkflowDocument=workflowPage->document().toJson();
    }
    const auto proj=activeWorkspaceProject();
    q->statusBar()->showMessage(
        QStringLiteral("已切换至联调工程：「%1」（方案 %2 个 · 会话标签 %3 个 · 快捷指令 %4 条 · 自动应答 %5 条）")
            .arg(proj.name).arg(profiles.size()).arg(sessionTabs.size()).arg(commands.size()).arg(autoReplyRules.size()),
        5000);
    return true;
}

void MainWindow::Impl::syncAutoReplyToControllers() {
    const bool enabled = autoReplyMasterCheck && autoReplyMasterCheck->isChecked();
    auto apply = [&](SessionController* ctrl) {
        if(!ctrl) return;
        ctrl->setAutoReplyRules(autoReplyRules);
        ctrl->setAutoReplyEnabled(enabled);
    };
    apply(c);
    apply(parkedController);
    for(auto& tab : sessionTabs) {
        apply(tab.c);
        apply(tab.parkedController);
    }
}

void MainWindow::Impl::refreshAutoReplyRules() {
    if(!autoReplyList) return;
    autoReplyList->clear();
    for(int i = 0; i < autoReplyRules.size(); ++i) {
        const auto rule = autoReplyRules[i];
        auto* item = new QListWidgetItem(autoReplyList);
        item->setSizeHint({220, 60});
        auto* row = new QWidget;
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(8, 6, 8, 6);
        rl->setSpacing(6);
        auto* en = new QCheckBox;
        en->setChecked(rule.enabled);
        rl->addWidget(en);
        QObject::connect(en, &QCheckBox::toggled, q, [this, i](bool on) {
            if(i >= 0 && i < autoReplyRules.size()) {
                autoReplyRules[i].enabled = on;
                QString err; saveAutoReplyRules(autoReplyRules, &err);
                syncAutoReplyToControllers();
            }
        });
        auto* info = new QVBoxLayout;
        info->setSpacing(2);
        auto* t = label(rule.name);
        t->setFont(design::font(12, false, true));
        t->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        const QString modeTxt = rule.matchMode == QStringLiteral("hex_exact") ? QStringLiteral("HEX精确")
                              : rule.matchMode == QStringLiteral("text_contains") ? QStringLiteral("文本包含")
                              : QStringLiteral("HEX包含");
        auto* sub = label(QStringLiteral("%1: %2 → %3%4")
            .arg(modeTxt, rule.pattern.left(24), rule.response.input.left(24),
                 rule.delayMs > 0 ? QStringLiteral(" (%1ms)").arg(rule.delayMs) : QString()));
        sub->setProperty("small", true);
        sub->setProperty("muted", true);
        sub->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        info->addWidget(t);
        info->addWidget(sub);
        rl->addLayout(info, 1);
        auto* ed = button(QStringLiteral("编辑"), ("autoReplyEdit" + QByteArray::number(i)).constData());
        ed->setProperty("textAction", true);
        auto* rm = button(QStringLiteral("删除"), ("autoReplyDelete" + QByteArray::number(i)).constData());
        rm->setProperty("textAction", true);
        rl->addWidget(ed);
        rl->addWidget(rm);
        QObject::connect(ed, &QPushButton::clicked, q, [this, i] { autoReplyList->setCurrentRow(i); editAutoReplyRule(false); });
        QObject::connect(rm, &QPushButton::clicked, q, [this, i] {
            if(i >= 0 && i < autoReplyRules.size()) {
                autoReplyRules.removeAt(i);
                QString err; saveAutoReplyRules(autoReplyRules, &err);
                refreshAutoReplyRules();
                syncAutoReplyToControllers();
            }
        });
        autoReplyList->setItemWidget(item, row);
    }
    syncAutoReplyToControllers();
}

void MainWindow::Impl::editAutoReplyRule(bool add) {
    const int idx = autoReplyList ? autoReplyList->currentRow() : -1;
    if(!add && (idx < 0 || idx >= autoReplyRules.size())) return;
    AutoReplyRule rule;
    if(!add) rule = autoReplyRules[idx];
    QDialog dialog(q);
    dialog.setObjectName("autoReplyDialog");
    dialog.setWindowTitle(add ? QStringLiteral("添加自动应答规则") : QStringLiteral("编辑自动应答规则"));
    dialog.resize(480, 460);
    auto* l = new QVBoxLayout(&dialog);
    auto* f = new QFormLayout;
    f->setRowWrapPolicy(QFormLayout::WrapAllRows);
    f->setVerticalSpacing(6);
    auto* name = named(new QLineEdit(rule.name), "autoReplyName");
    name->setPlaceholderText(QStringLiteral("例如：Modbus 握手应答"));
    auto* matchMode = combo({QStringLiteral("HEX 包含"), QStringLiteral("HEX 精确匹配"), QStringLiteral("文本包含")}, "autoReplyMatchMode");
    matchMode->setItemData(0, QStringLiteral("hex_contains"));
    matchMode->setItemData(1, QStringLiteral("hex_exact"));
    matchMode->setItemData(2, QStringLiteral("text_contains"));
    selectData(matchMode, rule.matchMode);
    auto* pattern = named(new QLineEdit(rule.pattern), "autoReplyPattern");
    pattern->setPlaceholderText(QStringLiteral("例如：01 03 00 00 或 PING"));
    auto* delay = spin(0, 10000, rule.delayMs, "autoReplyDelayMs");
    delay->setSuffix(" ms");
    auto* respFmt = combo({"HEX", QStringLiteral("文本")}, "autoReplyRespFormat");
    respFmt->setCurrentIndex(rule.response.hex ? 0 : 1);
    auto* respEnc = combo({"UTF-8", "GBK", "ASCII", "Latin-1"}, "autoReplyRespEncoding");
    respEnc->setCurrentText(rule.response.encoding);
    auto* respEol = eolCombo("autoReplyRespEol");
    selectEol(respEol, rule.response.eol);
    auto* respCrc = makeChecksumCombo("autoReplyRespChecksum");
    selectData(respCrc, rule.response.checksum);
    buddy(f, QStringLiteral("规则名称"), name);
    buddy(f, QStringLiteral("触发条件"), matchMode);
    buddy(f, QStringLiteral("匹配特征"), pattern);
    buddy(f, QStringLiteral("应答延时"), delay);
    buddy(f, QStringLiteral("回复格式"), respFmt);
    buddy(f, QStringLiteral("文本编码"), respEnc);
    buddy(f, QStringLiteral("附加换行"), respEol);
    buddy(f, QStringLiteral("附加校验"), respCrc);
    l->addLayout(f);
    auto* respInput = named(new QPlainTextEdit(rule.response.input), "autoReplyRespInput");
    respInput->setFont(design::font(12, true));
    respInput->setMaximumHeight(90);
    respInput->setPlaceholderText(QStringLiteral("输入自动回发的 HEX 或文本载荷"));
    l->addWidget(label(QStringLiteral("回复内容")));
    l->addWidget(respInput);
    auto* errLabel = label({}, "autoReplyDialogError");
    errLabel->setProperty("error", true);
    errLabel->setWordWrap(true);
    l->addWidget(errLabel);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    chineseButtons(buttons, QStringLiteral("保存规则"));
    l->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QString e;
        if(name->text().trimmed().isEmpty()) e = QStringLiteral("请填写规则名称。");
        else if(pattern->text().trimmed().isEmpty()) e = QStringLiteral("请填写匹配特征内容。");
        else {
            const bool isHexMatch = matchMode->currentData().toString() != QStringLiteral("text_contains");
            const auto mb = encodePayload(pattern->text(), isHexMatch, QStringLiteral("UTF-8"), QStringLiteral("none"), &e);
            if(e.isEmpty() && mb.isEmpty()) e = QStringLiteral("匹配特征解码后不能为空。");
            if(e.isEmpty()) {
                const auto rb = encodePayload(respInput->toPlainText(), respFmt->currentIndex() == 0, respEnc->currentText(), respEol->currentData().toString(), &e);
                if(e.isEmpty()) {
                    const auto full = appendChecksum(rb, respCrc->currentData().toString(), &e);
                    if(e.isEmpty() && full.isEmpty()) e = QStringLiteral("回复内容不能为空。");
                }
            }
        }
        if(!e.isEmpty()) { errLabel->setText(e); return; }
        dialog.accept();
    });
    if(dialog.exec() != QDialog::Accepted) return;
    rule.name = name->text().trimmed();
    rule.matchMode = matchMode->currentData().toString();
    rule.pattern = pattern->text();
    rule.delayMs = delay->value();
    rule.response.name = rule.name;
    rule.response.hex = respFmt->currentIndex() == 0;
    rule.response.encoding = respEnc->currentText();
    rule.response.eol = respEol->currentData().toString();
    rule.response.checksum = respCrc->currentData().toString();
    rule.response.input = respInput->toPlainText();
    if(add) autoReplyRules.push_back(rule);
    else autoReplyRules[idx] = rule;
    QString saveErr; saveAutoReplyRules(autoReplyRules, &saveErr);
    refreshAutoReplyRules();
}

void MainWindow::Impl::updateBatchControls() {
    if(!quickBatchRunButton||!quickSelectAll)return;
    int checkedCount=0;
    for(const auto& cmd:commands)if(cmd.batchChecked)++checkedCount;
    {
        const QSignalBlocker block(quickSelectAll);
        quickSelectAll->setEnabled(!commands.isEmpty()&&!batchRunning);
        quickSelectAll->setChecked(!commands.isEmpty()&&checkedCount==commands.size());
    }
    quickBatchRunButton->setText(batchRunning?QStringLiteral("■ 停止连发"):checkedCount>0?QStringLiteral("▶ 连发勾选 (%1)").arg(checkedCount):QStringLiteral("▶ 连发勾选"));
    quickBatchRunButton->setEnabled(batchRunning||(c&&c->connected()&&checkedCount>0));
    if(quickBatchScriptButton)quickBatchScriptButton->setEnabled(!batchRunning);
    if(quickBatchLoop)quickBatchLoop->setEnabled(!batchRunning);
    if(!batchRunning&&quickBatchStatus){
        quickBatchStatus->setText(checkedCount>0
            ? QStringLiteral("已勾选 %1 条指令，就绪后点击「▶ 连发勾选」按序发送").arg(checkedCount)
            : QStringLiteral("勾选多条指令后点击「▶ 连发勾选」，或点右上角「多行批处理」"));
    }
}

void MainWindow::Impl::stopBatchSend(const QString& reason) {
    if(batchSendTimer)batchSendTimer->stop();
    const bool wasRunning=batchRunning;
    batchRunning=false;
    batchQueue.clear();
    batchQueuePos=0;
    updateBatchControls();
    if(wasRunning&&!reason.isEmpty()){
        if(quickBatchStatus)quickBatchStatus->setText(reason);
        q->statusBar()->showMessage(reason,3000);
    }
}

void MainWindow::Impl::startBatchCheckedCommands() {
    if(batchRunning){stopBatchSend(QStringLiteral("已手动停止批量发送"));return;}
    if(!c||!c->connected()){showError(QStringLiteral("请先建立连接或绑定端口后再执行批量发送。"));return;}
    if(c->periodicActive()){showError(QStringLiteral("请先停止当前周期发送，再执行批量连发。"));return;}
    if(workflowPage&&workflowPage->runner()->active()){showError(QStringLiteral("工作流运行中，请先停止流程再手动发送。"));return;}
    batchQueue.clear();
    for(const auto& cmd:commands){
        if(!cmd.batchChecked)continue;
        BatchQueueItem item;
        item.isDelay=false;
        item.delayMs=std::max(0,cmd.batchDelayMs);
        item.cmd=cmd;
        batchQueue.push_back(item);
    }
    if(batchQueue.isEmpty()){showError(QStringLiteral("请先勾选至少一条快捷指令。"));return;}
    batchQueuePos=0;
    batchRoundsDone=0;
    batchLooping=quickBatchLoop&&quickBatchLoop->isChecked();
    batchRunning=true;
    updateBatchControls();
    stepBatchSend();
}

void MainWindow::Impl::startBatchGroupCommands(const QString& groupKey) {
    if(batchRunning){stopBatchSend(QStringLiteral("已手动停止批量发送"));return;}
    if(!c||!c->connected()){showError(QStringLiteral("请先建立连接或绑定端口后再执行分组连发。"));return;}
    if(c->periodicActive()){showError(QStringLiteral("请先停止当前周期发送，再执行分组连发。"));return;}
    if(workflowPage&&workflowPage->runner()->active()){showError(QStringLiteral("工作流运行中，请先停止流程再手动发送。"));return;}
    const bool isUngrouped=(groupKey==QStringLiteral("__ungrouped__"));
    batchQueue.clear();
    for(const auto& cmd:commands){
        const QString g=cmd.group.trimmed();
        if(isUngrouped?!g.isEmpty():(g!=groupKey))continue;
        BatchQueueItem item;
        item.isDelay=false;
        item.delayMs=std::max(0,cmd.batchDelayMs);
        item.cmd=cmd;
        batchQueue.push_back(item);
    }
    if(batchQueue.isEmpty()){showError(QStringLiteral("该分组下暂无可发送的指令。"));return;}
    batchQueuePos=0;
    batchRoundsDone=0;
    batchLooping=quickBatchLoop&&quickBatchLoop->isChecked();
    batchRunning=true;
    updateBatchControls();
    stepBatchSend();
}

void MainWindow::Impl::startBatchScriptRunner() {
    if(batchRunning){stopBatchSend(QStringLiteral("已停止当前批量发送"));return;}
    if(quickVarsInput&&lastBatchScript.varsText.isEmpty())lastBatchScript.varsText=quickVarsInput->text();
    lastBatchScript.defaultHex=(sendFormat&&sendFormat->currentIndex()==0);
    if(!ui::openBatchScriptDialog(q,&lastBatchScript))return;
    if(quickVarsInput)quickVarsInput->setText(lastBatchScript.varsText);
    if(!c||!c->connected()){showError(QStringLiteral("请先建立连接或绑定端口后再执行多行批处理。"));return;}
    if(c->periodicActive()){showError(QStringLiteral("请先停止当前周期发送，再执行多行批处理。"));return;}
    if(workflowPage&&workflowPage->runner()->active()){showError(QStringLiteral("工作流运行中，请先停止流程再手动发送。"));return;}
    const auto steps=parseBatchScript(lastBatchScript.script,lastBatchScript.defaultHex,lastBatchScript.defaultDelayMs);
    if(steps.isEmpty()){showError(QStringLiteral("批处理脚本中没有可发送的指令行。"));return;}
    batchQueue.clear();
    const QString curEnc=encoding?encoding->currentText():QStringLiteral("UTF-8");
    const QString curEol=eol?eol->currentData().toString():QStringLiteral("none");
    const QString curCrc=checksumCombo?checksumCombo->currentData().toString():QStringLiteral("none");
    for(const auto& s:steps){
        BatchQueueItem item;
        item.isDelay=s.isDelay;
        item.delayMs=s.delayMs;
        if(!s.isDelay){
            item.cmd.name=s.label;
            item.cmd.input=s.payload;
            item.cmd.hex=s.hex;
            item.cmd.encoding=curEnc;
            item.cmd.eol=curEol;
            item.cmd.checksum=curCrc;
            item.cmd.batchDelayMs=s.delayMs;
        }
        batchQueue.push_back(item);
    }
    batchQueuePos=0;
    batchRoundsDone=0;
    batchLooping=lastBatchScript.loop;
    batchRunning=true;
    updateBatchControls();
    stepBatchSend();
}

void MainWindow::Impl::stepBatchSend() {
    if(!batchRunning)return;
    if(!c||!c->connected()){stopBatchSend(QStringLiteral("连接已断开，批量发送已停止"));return;}
    if(batchQueuePos>=batchQueue.size()){
        ++batchRoundsDone;
        if(batchLooping&&!batchQueue.isEmpty()){
            batchQueuePos=0;
        }else{
            stopBatchSend(QStringLiteral("✓ 批量发送完成（共 %1 步 / %2 轮）").arg(batchQueue.size()).arg(batchRoundsDone));
            return;
        }
    }
    const auto item=batchQueue[batchQueuePos];
    const int displayStep=batchQueuePos+1;
    const int totalSteps=batchQueue.size();
    ++batchQueuePos;
    if(item.isDelay){
        if(quickBatchStatus)quickBatchStatus->setText(QStringLiteral("批处理中：%1/%2 · 等待 %3 ms（第 %4 轮）").arg(displayStep).arg(totalSteps).arg(item.delayMs).arg(batchRoundsDone+1));
        batchSendTimer->start(std::max(1,item.delayMs));
        return;
    }
    const auto vars=quickVarsInput?parseQuickVars(quickVarsInput->text()):QMap<QString,QString>{};
    const QString resolved=substituteCommandVars(item.cmd.input,vars);
    QString err;
    auto bytes=encodePayload(resolved,item.cmd.hex,item.cmd.encoding,item.cmd.eol,&err);
    if(err.isEmpty())bytes=appendChecksum(bytes,item.cmd.checksum,&err);
    if(!err.isEmpty()){
        stopBatchSend(QStringLiteral("批量发送中断（%1）：%2").arg(item.cmd.name,err));
        showError(QStringLiteral("批量发送第 %1 步（%2）失败：%3").arg(displayStep).arg(item.cmd.name,err));
        return;
    }
    std::optional<Endpoint> udpTarget;
    if(c->config().kind==TransportKind::Udp)udpTarget=Endpoint{toStd(remoteAddress->text().trimmed()),std::uint16_t(remotePort->value())};
    const auto clientId=clientTarget->currentData().toULongLong();
    const bool all=broadcast->isChecked();
    if(!c->send(bytes,clientId,all,udpTarget)){
        const QString sendErr=c->lastError().isEmpty()?QStringLiteral("发送队列繁忙或目标无效"):c->lastError();
        stopBatchSend(QStringLiteral("批量发送中断（%1）：%2").arg(item.cmd.name,sendErr));
        showError(sendErr);
        return;
    }
    if(quickBatchStatus){
        quickBatchStatus->setText(QStringLiteral("正在连发 %1/%2：%3（%4 B · 第 %5 轮）").arg(displayStep).arg(totalSteps).arg(item.cmd.name).arg(bytes.size()).arg(batchRoundsDone+1));
    }
    const bool hasMore=(batchQueuePos<batchQueue.size())||batchLooping;
    if(hasMore)batchSendTimer->start(std::max(1,item.delayMs));
    else stepBatchSend();
}

void MainWindow::Impl::refreshParserRules() {
    for(auto& r:parserRules)r.ensureStableIds();
    analysisPipeline.setRules(parserRules);
    if(parserPanel){
        analysisPipeline.setRulesEnabled(parserPanel->masterEnabled());
        parserPanel->setRules(parserRules);
    }
}

void MainWindow::Impl::editParserRule(bool add, int row) {
    ProtocolParserRule rule;
    if(!add){
        if(row<0||row>=parserRules.size())return;
        rule=parserRules[row];
    }
    if(!ui::editProtocolParserRuleDialog(q,&rule,add))return;
    rule.ensureStableIds();
    if(add)parserRules.push_back(rule);
    else parserRules[row]=rule;
    QString err;if(saveProtocolParserRules(parserRules,&err))corruptedAssets.remove(QStringLiteral("parser-rules.json"));else if(!err.isEmpty())showError(err);
    refreshParserRules();
}

void MainWindow::Impl::clearParserLiveBoard() {
    if(parserPanel)parserPanel->clearLiveBoard();
}

void MainWindow::Impl::applyAnalysisBatch(const AnalysisBatch& batch) {
    if(waveformPlot){
        waveformPlot->setAnalysisSlotStatus(batch.slotFull,batch.statusMessage);
        if(batch.gapOccurred)waveformPlot->markGap(batch.gapReason);
        if(!batch.samples.isEmpty())waveformPlot->appendSamples(batch.samples);
    }
    if(parserPanel)parserPanel->applyBatch(batch);
}

void MainWindow::Impl::cancelReplayJob() {
    if(replayJob){
        replayJob->cancel.store(true,std::memory_order_relaxed);
        replayJob.reset();
    }
}

void MainWindow::Impl::replayCaptureInWorkbench(const QString& capturePath) {
    if(capturePath.isEmpty())return;
    cancelReplayJob();
    analysisPipeline.detach();
    clearParserLiveBoard();

    const QString fileName=QFileInfo(capturePath).fileName();
    if(waveformPlot){
        waveformPlot->enterReplayMode(QStringLiteral("%1 · 正在后台流式回放…").arg(fileName));
    }
    navigate(0);
    if(workspaceModeButtons[0])workspaceModeButtons[0]->click();
    if(dataTabs)dataTabs->setCurrentIndex(3);

    auto job=std::make_shared<ReplayJob>();
    job->fileName=fileName;
    replayJob=job;
    const auto rulesSnapshot=parserRules;
    const bool rulesOn=!parserPanel||parserPanel->masterEnabled();
    const auto plotMode=waveformPlot?waveformPlot->sourceMode():AnalysisSourceMode::ParserRules;

    if(!replayWorker.submit([job,capturePath,rulesSnapshot,rulesOn,plotMode]{
        try{
            AnalysisPipeline pipe;
            pipe.setRules(rulesSnapshot);
            pipe.setRulesEnabled(rulesOn);
            pipe.setPlotMode(plotMode);
            pipe.setSessionId(QStringLiteral("replay:%1").arg(job->fileName));
            job->success=pipe.replayCaptureFileStreaming(
                capturePath,
                [&](AnalysisBatch&& chunk, std::uint64_t done, std::uint64_t total) -> bool {
                    if(job->cancel.load(std::memory_order_relaxed))return false;
                    job->bytesDone.store(done,std::memory_order_relaxed);
                    job->bytesTotal.store(total,std::memory_order_relaxed);
                    job->totalSamples.fetch_add(std::uint64_t(chunk.samples.size()),std::memory_order_relaxed);
                    job->totalFrames.fetch_add(std::uint64_t(chunk.decodedFrames.size()),std::memory_order_relaxed);
                    // Backpressure: cap pending chunk queue to avoid unbounded RAM growth on huge captures
                    for(int spins=0;spins<2000&&!job->cancel.load(std::memory_order_relaxed);++spins){
                        {
                            std::lock_guard<std::mutex> lk(job->chunkMutex);
                            if(job->pendingChunks.size()<32){
                                job->pendingChunks.push_back(std::move(chunk));
                                return true;
                            }
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    }
                    return !job->cancel.load(std::memory_order_relaxed);
                },
                &job->summary,
                &job->error,
                256);
        }catch(const std::exception& e){
            job->error=QString::fromUtf8(e.what());
        }catch(...){
            job->error=QStringLiteral("离线回放遇到未知错误。");
        }
        job->complete();
    })){
        job->error=QStringLiteral("无法启动后台回放线程。");
        job->complete();
    }
}

void MainWindow::Impl::pollReplay() {
    if(!replayJob)return;
    const auto job=replayJob;
    std::deque<AnalysisBatch> drained;
    {
        std::lock_guard<std::mutex> lk(job->chunkMutex);
        int take=0;
        while(!job->pendingChunks.empty()&&take<6){
            drained.push_back(std::move(job->pendingChunks.front()));
            job->pendingChunks.pop_front();
            ++take;
        }
    }
    for(const auto& chunk:drained)applyAnalysisBatch(chunk);

    const bool finished=job->finished.load(std::memory_order_acquire);
    bool queueEmpty=false;
    {
        std::lock_guard<std::mutex> lk(job->chunkMutex);
        queueEmpty=job->pendingChunks.empty();
    }
    const auto done=job->bytesDone.load(std::memory_order_relaxed);
    const auto total=job->bytesTotal.load(std::memory_order_relaxed);
    const auto samples=job->totalSamples.load(std::memory_order_relaxed);
    const auto frames=job->totalFrames.load(std::memory_order_relaxed);

    if(waveformPlot&&(!finished||!queueEmpty)){
        const int pct=total?int(std::min<std::uint64_t>(100,(done*100)/total)):0;
        waveformPlot->updateReplayBanner(QStringLiteral("%1 · 后台流式回放 %2% · 已解码 %3 帧 / %4 数值样本")
            .arg(job->fileName).arg(pct).arg(frames).arg(samples));
        return;
    }
    if(finished&&queueEmpty){
        replayJob.reset();
        if(job->cancel.load(std::memory_order_relaxed))return;
        if(job->success){
            if(waveformPlot){
                waveformPlot->updateReplayBanner(QStringLiteral("%1 · 共 %2 条记录 (%3) · %4 个数值样本")
                    .arg(job->fileName)
                    .arg(job->summary.records)
                    .arg(job->summary.complete?QStringLiteral("完整录制"):QStringLiteral("未收尾录制"))
                    .arg(samples));
            }
            q->statusBar()->showMessage(QStringLiteral("已流式回放采集文件：%1（匹配 %2 帧 · %3 数值样本）")
                .arg(job->fileName).arg(frames).arg(samples),5000);
        }else{
            showError(QStringLiteral("离线回放失败：%1").arg(job->error));
        }
    }
}

void MainWindow::Impl::feedParserRecords(const std::vector<DataRecord>& records) {
    AnalysisBatch batch;
    for(const auto& r:records)analysisPipeline.processRecord(r,&batch);
    applyAnalysisBatch(batch);
}

void MainWindow::Impl::updateSelectedRecordParserBreakdown(const DataRecord* r) {
    if(parserPanel)parserPanel->updateSelectedRecordBreakdown(parserRules,r);
}

bool MainWindow::Impl::handleInteractiveShellKey(QKeyEvent* ke) {
    if (!ke) return false;
    const auto mods = ke->modifiers();
    // Preserve Ctrl+C copy when the user has highlighted text in the terminal view.
    if ((mods & Qt::ControlModifier) && ke->key() == Qt::Key_C) {
        if (streamView && streamView->textCursor().hasSelection()) return false;
    }
    if (!c || !c->connected()) {
        q->statusBar()->showMessage(QStringLiteral("交互终端：当前未连接设备，按键未发送。"), 2500);
        return true;
    }
    if (workflowOwnsUi() || c->hasExclusiveSendLease()) {
        q->statusBar()->showMessage(QStringLiteral("交互终端：发送通道正被工作流或文件传输独占。"), 2500);
        return true;
    }
    QByteArray out;
    if ((mods & Qt::ControlModifier) && ke->key() == Qt::Key_C) {
        out = QByteArray(1, '\x03');
    } else if ((mods & Qt::ControlModifier) && ke->key() == Qt::Key_D) {
        out = QByteArray(1, '\x04');
    } else if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
        const QString eolVal = eol ? eol->currentData().toString() : QStringLiteral("CR");
        if (eolVal == QStringLiteral("CRLF")) out = QByteArray("\r\n");
        else if (eolVal == QStringLiteral("LF")) out = QByteArray("\n");
        else out = QByteArray("\r");
    } else if (ke->key() == Qt::Key_Backspace) {
        out = QByteArray(1, '\x08');
    } else if (ke->key() == Qt::Key_Tab) {
        out = QByteArray(1, '\t');
    } else if (ke->key() == Qt::Key_Escape) {
        out = QByteArray(1, '\x1b');
    } else if (ke->key() == Qt::Key_Up) {
        out = QByteArray("\x1b[A");
    } else if (ke->key() == Qt::Key_Down) {
        out = QByteArray("\x1b[B");
    } else if (ke->key() == Qt::Key_Right) {
        out = QByteArray("\x1b[C");
    } else if (ke->key() == Qt::Key_Left) {
        out = QByteArray("\x1b[D");
    } else if (!(mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) && !ke->text().isEmpty()) {
        out = ke->text().toUtf8();
    } else {
        return false;
    }
    std::optional<Endpoint> udpTarget;
    if (c->config().kind == TransportKind::Udp)
        udpTarget = Endpoint{toStd(remoteAddress->text().trimmed()), std::uint16_t(remotePort->value())};
    const auto clientId = clientTarget->currentData().toULongLong();
    const bool all = broadcast->isChecked();
    if (!c->send(out, clientId, all, udpTarget)) {
        showError(c->lastError().isEmpty() ? QStringLiteral("交互终端发送失败") : c->lastError());
    }
    return true;
}

void MainWindow::Impl::openFileTransferDialog() {
    if (!c || !c->connected()) {
        showError(QStringLiteral("请先建立连接后再发送文件。"));
        return;
    }
    if (fileTransfer && fileTransfer->active()) {
        showError(QStringLiteral("已有文件传输任务正在运行，请先等待完成或取消。"));
        return;
    }
    QDialog dlg(q);
    dlg.setObjectName(QStringLiteral("fileTransferDialog"));
    dlg.setWindowTitle(QStringLiteral("发送文件 / XMODEM 传输"));
    dlg.resize(500, 320);
    auto* l = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setVerticalSpacing(8);

    auto* pathEdit = named(new QLineEdit, "fileTransferPath");
    pathEdit->setPlaceholderText(QStringLiteral("选择待发送的固件 .bin / 配置文件 / 任意二进制文件"));
    auto* browseBtn = button(QStringLiteral("浏览…"), "fileTransferBrowse");
    auto* pathRow = rowLayout();
    pathRow->addWidget(pathEdit, 1);
    pathRow->addWidget(browseBtn);
    buddy(form, QStringLiteral("本地文件"), panel(pathRow));

    auto* modeBox = combo({
        QStringLiteral("原始分包发送（流式/块控速）"),
        QStringLiteral("XMODEM-128 (CRC16)"),
        QStringLiteral("XMODEM-1K (CRC16)"),
        QStringLiteral("YMODEM-1K (CRC16 · 带文件名与长度)")
    }, "fileTransferMode");
    buddy(form, QStringLiteral("传输协议"), modeBox);

    auto* chunkSpin = spin(16, 65536, 256, "fileTransferChunkBytes");
    chunkSpin->setSuffix(QStringLiteral(" B"));
    auto* intervalSpin = spin(0, 10000, 20, "fileTransferIntervalMs");
    intervalSpin->setSuffix(QStringLiteral(" ms"));
    auto* timeoutSpin = spin(500, 30000, 3000, "fileTransferTimeoutMs");
    timeoutSpin->setSuffix(QStringLiteral(" ms"));
    auto* retrySpin = spin(1, 20, 5, "fileTransferMaxRetries");
    retrySpin->setSuffix(QStringLiteral(" 次"));
    buddy(form, QStringLiteral("每包大小（原始分包）"), chunkSpin);
    buddy(form, QStringLiteral("包间延时（原始分包）"), intervalSpin);
    buddy(form, QStringLiteral("应答超时（XMODEM）"), timeoutSpin);
    buddy(form, QStringLiteral("最大重试次数（XMODEM）"), retrySpin);
    l->addLayout(form);

    auto* note = label(QStringLiteral("说明：传输期间将申请独占发送租约并自动挂起自动应答；XMODEM 要求当前会话接收分帧为「无分帧」。"), "fileTransferNote");
    note->setProperty("small", true);
    note->setProperty("muted", true);
    note->setWordWrap(true);
    l->addWidget(note);

    auto updateFields = [&] {
        const bool raw = (modeBox->currentIndex() == 0);
        form->setRowVisible(chunkSpin, raw);
        form->setRowVisible(intervalSpin, raw);
        form->setRowVisible(timeoutSpin, !raw);
        form->setRowVisible(retrySpin, !raw);
    };
    QObject::connect(modeBox, &QComboBox::currentIndexChanged, &dlg, updateFields);
    updateFields();

    QObject::connect(browseBtn, &QPushButton::clicked, &dlg, [&] {
        const QString p = QFileDialog::getOpenFileName(&dlg, QStringLiteral("选择待发送文件"));
        if (!p.isEmpty()) pathEdit->setText(p);
    });

    auto* errLbl = label({}, "fileTransferDialogError");
    errLbl->setProperty("error", true);
    errLbl->setWordWrap(true);
    l->addWidget(errLbl);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("开始发送"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    l->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (pathEdit->text().trimmed().isEmpty() || !QFileInfo::exists(pathEdit->text().trimmed())) {
            errLbl->setText(QStringLiteral("请选择有效的本地文件。"));
            return;
        }
        dlg.accept();
    });
    if (dlg.exec() != QDialog::Accepted) return;

    FileTransferOptions opts;
    opts.filePath = pathEdit->text().trimmed();
    opts.mode = static_cast<FileTransferMode>(modeBox->currentIndex());
    opts.chunkBytes = chunkSpin->value();
    opts.intervalMs = intervalSpin->value();
    opts.timeoutMs = timeoutSpin->value();
    opts.maxRetries = retrySpin->value();
    opts.targetClientId = clientTarget->currentData().toULongLong();
    opts.broadcast = broadcast->isChecked();
    if (c->config().kind == TransportKind::Udp)
        opts.udpTarget = Endpoint{toStd(remoteAddress->text().trimmed()), std::uint16_t(remotePort->value())};

    QString startErr;
    if (!fileTransfer->start(c, opts, &startErr)) {
        showError(startErr);
        return;
    }
    updateState();
}

void MainWindow::Impl::onFileTransferProgress(const FileTransferProgress& p) {
    if (!fileTransferBar || !fileTransferStatus || !fileTransferProgress || !fileTransferCancel) return;
    fileTransferBar->show();
    fileTransferStatus->setText(p.statusText);
    const std::uint64_t denom = std::max<std::uint64_t>(1, p.totalBytes);
    const std::uint64_t numer = p.confirmedBytes > 0 ? p.confirmedBytes : p.queuedBytes;
    fileTransferProgress->setValue(int(std::min<std::uint64_t>(1000, (numer * 1000) / denom)));
    fileTransferCancel->setVisible(p.active);
    if (!p.active) {
        if (!p.errorText.isEmpty() && !p.canceled) showError(p.errorText);
        else q->statusBar()->showMessage(p.statusText, 6000);
        updateState();
    }
}

void MainWindow::Impl::setupLocalMcpHandlers() {
    if (!mcpBridge) return;
    auto resolveTab = [this](const QString& sid) -> int {
        const QString s = sid.trimmed();
        if (s.startsWith(QStringLiteral("tab-"), Qt::CaseInsensitive)) {
            bool ok = false;
            const int num = s.mid(4).toInt(&ok);
            if (ok && num >= 1 && num <= int(sessionTabs.size())) return num - 1;
        }
        return -1;
    };
    auto tabController = [this](int idx) -> SessionController* {
        if (idx < 0 || idx >= int(sessionTabs.size())) return nullptr;
        if (idx == currentSessionTab) return parkedController ? parkedController : c;
        const auto& t = sessionTabs[std::size_t(idx)];
        return t.parkedController ? t.parkedController : t.c;
    };
    auto tabModel = [this](int idx) -> RecordModel* {
        if (idx < 0 || idx >= int(sessionTabs.size())) return nullptr;
        if (idx == currentSessionTab) return parkedModel ? parkedModel : model;
        const auto& t = sessionTabs[std::size_t(idx)];
        return t.parkedModel ? t.parkedModel : t.model;
    };

    LocalMcpBridge::Handlers h;
    h.listSessions = [this, tabController] {
        QJsonArray arr;
        for (int i = 0; i < int(sessionTabs.size()); ++i) {
            auto* ctrl = tabController(i);
            if (!ctrl) continue;
            const auto st = ctrl->statistics();
            arr.append(QJsonObject{
                {"sessionId", QStringLiteral("tab-%1").arg(i + 1)},
                {"tabIndex", i + 1},
                {"activeInUi", i == currentSessionTab},
                {"name", fromStd(ctrl->config().name)},
                {"transport", transportText(ctrl->config().kind)},
                {"connected", ctrl->connected()},
                {"localEndpoint", endpointText(ctrl->localEndpoint())},
                {"rxBytes", qint64(st.rxBytes)},
                {"txBytes", qint64(st.txBytes)},
                {"recording", ctrl->recording()}
            });
        }
        return arr;
    };
    h.sessionExists = [resolveTab](const QString& sid) {
        return resolveTab(sid) >= 0;
    };
    h.readRecentRecords = [resolveTab, tabModel](const QString& sid, int limit, bool redactSensitive) {
        QJsonArray arr;
        const int idx = resolveTab(sid);
        auto* m = tabModel(idx);
        if (!m) return arr;
        const int total = m->rowCount();
        const int start = std::max(0, total - limit);
        for (int r = start; r < total; ++r) {
            const auto* rec = m->record(r);
            if (!rec) continue;
            const auto raw = recordBytes(*rec);
            const QString rawUtf8 = QString::fromUtf8(raw);
            QString outUtf8 = rawUtf8;
            QString outHex = hexBytes(raw);
            bool redacted = false;
            if (redactSensitive) {
                const auto rd = redactSensitiveTextForMcp(rawUtf8);
                if (rd.redacted) {
                    outUtf8 = rd.utf8;
                    outHex = QStringLiteral("[REDACTED_SENSITIVE_HEX]");
                    redacted = true;
                }
            }
            arr.append(QJsonObject{
                {"sessionId", sid},
                {"sequence", QString::number(rec->sequence)},
                {"timestampUs", QString::number(rec->timestampUs)},
                {"direction", recordDirection(rec->direction)},
                {"length", int(raw.size())},
                {"hex", outHex},
                {"utf8", outUtf8},
                {"redacted", redacted}
            });
        }
        return arr;
    };
    h.getParsedFields = [this, resolveTab, tabController](const QString& sid) {
        if (!parserPanel) return QJsonArray{};
        const int idx = resolveTab(sid);
        auto* ctrl = tabController(idx);
        if (!ctrl) return QJsonArray{};
        // Return decoded fields belonging to the requested session (when sessionId is tagged)
        const QString expectedPrefix = QStringLiteral("session:%1#").arg(fromStd(ctrl->config().name));
        QJsonArray all = parserPanel->snapshotParsedFields();
        QJsonArray matched;
        for (const auto& item : all) {
            const QString fSid = item.toObject().value("sessionId").toString();
            if (fSid.isEmpty() || fSid == sid || fSid.startsWith(expectedPrefix)) {
                QJsonObject o = item.toObject();
                o["sessionId"] = sid;
                matched.append(o);
            }
        }
        return matched;
    };
    h.sendPayload = [this, resolveTab, tabController](const QString& sid, const QString& input, bool hex) {
        const int idx = resolveTab(sid);
        auto* ctrl = tabController(idx);
        if (!ctrl || !ctrl->connected()) {
            return QJsonObject{{"ok", false}, {"sessionId", sid}, {"error", QStringLiteral("目标会话 %1 未连接").arg(sid)}};
        }
        if (ctrl->hasExclusiveSendLease() || (workflowOwnsUi() && workflowPage->runner()->usesSession(ctrl))) {
            return QJsonObject{{"ok", false}, {"sessionId", sid}, {"error", QStringLiteral("目标会话 %1 发送通道正被独占").arg(sid)}};
        }
        QString err;
        const auto bytes = encodePayload(input, hex, QStringLiteral("UTF-8"), QStringLiteral("none"), &err);
        if (!err.isEmpty()) return QJsonObject{{"ok", false}, {"sessionId", sid}, {"error", err}};
        std::optional<Endpoint> udpTarget;
        if (ctrl->config().kind == TransportKind::Udp) {
            const auto cfg = ctrl->config();
            if (!cfg.remoteAddress.empty() && cfg.remotePort > 0)
                udpTarget = Endpoint{cfg.remoteAddress, cfg.remotePort};
        }
        const bool ok = ctrl->send(bytes, 0, false, udpTarget);
        return QJsonObject{{"ok", ok}, {"sessionId", sid}, {"bytesSubmitted", int(bytes.size())}, {"error", ok ? QString() : ctrl->lastError()}};
    };
    mcpBridge->setHandlers(std::move(h));
}

void MainWindow::Impl::openLocalMcpBridgeDialog() {
    if (!mcpBridge) return;
    QDialog dlg(q);
    dlg.setObjectName(QStringLiteral("localMcpBridgeDialog"));
    dlg.setWindowTitle(QStringLiteral("本地 AI / MCP 桥接（仅限 127.0.0.1 · 默认只读脱敏）"));
    dlg.resize(580, 490);
    auto* l = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setVerticalSpacing(8);

    auto* enableCheck = named(new QCheckBox(QStringLiteral("启用本地 MCP HTTP 桥接 (127.0.0.1)")), "mcpEnableCheck");
    enableCheck->setChecked(mcpBridge->isListening());
    auto* portSpin = spin(0, 65535, mcpBridge->isListening() ? int(mcpBridge->serverPort()) : 18765, "mcpPortSpin");
    portSpin->setSpecialValueText(QStringLiteral("系统自动分配"));
    auto* urlEdit = named(new QLineEdit(mcpBridge->endpointUrl()), "mcpEndpointUrl");
    urlEdit->setReadOnly(true);
    auto* tokenEdit = named(new QLineEdit(mcpBridge->bearerToken()), "mcpBearerToken");
    tokenEdit->setReadOnly(true);
    auto* copyTokenBtn = button(QStringLiteral("复制 Token"), "mcpCopyTokenButton");
    auto* regenBtn = button(QStringLiteral("重置 Token"), "mcpRegenTokenButton");
    auto* tokenRow = rowLayout();
    tokenRow->addWidget(tokenEdit, 1);
    tokenRow->addWidget(copyTokenBtn);
    tokenRow->addWidget(regenBtn);

    auto* pinCombo = named(new QComboBox, "mcpPinnedSessionCombo");
    pinCombo->addItem(QStringLiteral("允许按调用方 sessionId 显式指定（默认 tab-1）"), QString());
    for (int i = 0; i < int(sessionTabs.size()); ++i) {
        const QString sid = QStringLiteral("tab-%1").arg(i + 1);
        pinCombo->addItem(QStringLiteral("仅锁定至 %1（拒绝跨会话访问）").arg(sid), sid);
    }
    const int pinIdx = pinCombo->findData(mcpBridge->pinnedSessionId());
    if (pinIdx >= 0) pinCombo->setCurrentIndex(pinIdx);

    auto* redactCheck = named(new QCheckBox(QStringLiteral("自动脱敏敏感凭据（Authorization / Token / Password / Cookie，含对应 HEX）")), "mcpRedactSensitiveCheck");
    redactCheck->setChecked(mcpBridge->redactSensitive());

    auto* writeCheck = named(new QCheckBox(QStringLiteral("允许 AI 执行写操作 send_payload（默认关闭，谨慎开启）")), "mcpAllowWriteCheck");
    writeCheck->setChecked(mcpBridge->allowWriteTools());

    form->addRow(enableCheck);
    buddy(form, QStringLiteral("监听端口（仅绑定 127.0.0.1）"), portSpin);
    buddy(form, QStringLiteral("MCP 端点地址"), urlEdit);
    buddy(form, QStringLiteral("Authorization Bearer Token"), panel(tokenRow));
    buddy(form, QStringLiteral("会话隔离策略"), pinCombo);
    form->addRow(redactCheck);
    form->addRow(writeCheck);
    l->addLayout(form);

    auto* auditTitle = label(QStringLiteral("最近调用审计日志"), "mcpAuditTitle");
    auditTitle->setProperty("small", true);
    l->addWidget(auditTitle);
    auto* auditView = named(new QPlainTextEdit, "mcpAuditLog");
    auditView->setReadOnly(true);
    auditView->setFont(design::font(11, true));
    auditView->setPlainText(mcpBridge->auditLog().join('\n'));
    l->addWidget(auditView, 1);

    auto* errLbl = label({}, "mcpDialogError");
    errLbl->setProperty("error", true);
    errLbl->setWordWrap(true);
    l->addWidget(errLbl);

    auto syncState = [&] {
        portSpin->setEnabled(!mcpBridge->isListening());
        urlEdit->setText(mcpBridge->endpointUrl());
        auditView->setPlainText(mcpBridge->auditLog().join('\n'));
        updateState();
    };
    QObject::connect(enableCheck, &QCheckBox::toggled, &dlg, [&](bool on) {
        errLbl->clear();
        if (on) {
            QString err;
            if (!mcpBridge->start(std::uint16_t(portSpin->value()), &err)) {
                errLbl->setText(err);
                const QSignalBlocker b(enableCheck);
                enableCheck->setChecked(false);
            }
        } else {
            mcpBridge->stop();
        }
        syncState();
    });
    QObject::connect(pinCombo, &QComboBox::currentIndexChanged, &dlg, [&](int) {
        mcpBridge->setPinnedSessionId(pinCombo->currentData().toString());
    });
    QObject::connect(redactCheck, &QCheckBox::toggled, &dlg, [&](bool on) {
        mcpBridge->setRedactSensitive(on);
    });
    QObject::connect(writeCheck, &QCheckBox::toggled, &dlg, [&](bool on) {
        mcpBridge->setAllowWriteTools(on);
    });
    QObject::connect(copyTokenBtn, &QPushButton::clicked, &dlg, [&] {
        QApplication::clipboard()->setText(tokenEdit->text());
    });
    QObject::connect(regenBtn, &QPushButton::clicked, &dlg, [&] {
        tokenEdit->setText(mcpBridge->regenerateToken());
    });

    auto* closeBtn = new QDialogButtonBox(QDialogButtonBox::Close);
    closeBtn->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    QObject::connect(closeBtn, &QDialogButtonBox::rejected, &dlg, &QDialog::accept);
    l->addWidget(closeBtn);
    dlg.exec();
}

MainWindow::MainWindow(SessionController* controller,QWidget* parent):QMainWindow(parent),d(std::make_unique<Impl>(this,controller)){}
MainWindow::~MainWindow()=default;
void MainWindow::closeEvent(QCloseEvent* event) {
    // A parent close never guarantees delivery of a child closeEvent. Keep
    // the draft and current operation intact until the user's decision.
    const bool untouchedExample=d->workflowPage&&d->workflowPage->document().toJson()==d->initialWorkflowDocument&&!d->workflowPage->runner()->active();
    if(d->workflowPage&&!untouchedExample&&!d->workflowPage->confirmLeave()){event->ignore();return;}
    if((d->httpPage&&(d->httpPage->session()->active()||d->httpPage->backendApiSession()->active()||d->httpPage->authenticationSession()->active()))||(d->webSocketPage&&d->webSocketPage->session()->active())||d->httpPage->dirty()||d->webSocketPage->dirty()){
        QMessageBox confirm(this);confirm.setObjectName("manualProtocolExitConfirmation");confirm.setWindowTitle(QStringLiteral("退出协议调试"));confirm.setText(QStringLiteral("退出会取消HTTP请求、后端定义读取和认证活动，释放WebSocket连接，并放弃未保存的协议编辑。已保存的请求与连接配置保留；不会自动保存凭据。"));
        auto* leave=confirm.addButton(QStringLiteral("退出并释放活动"),QMessageBox::AcceptRole);auto* keep=confirm.addButton(QStringLiteral("保留当前窗口"),QMessageBox::RejectRole);confirm.setDefaultButton(keep);confirm.exec();if(confirm.clickedButton()!=leave){event->ignore();return;}
    }
    d->cancelReplayJob();
    if(d->fileTransfer)d->fileTransfer->cancel();
    if(d->mcpBridge)d->mcpBridge->stop();
    if(d->modbusPage)d->modbusPage->stopAll();
    if(d->mqttPage)d->mqttPage->stopAll();
    if(d->bridgePage)d->bridgePage->stopBridge();
    d->analysisPipeline.detach();
    if(d->httpPage){d->httpPage->session()->cancel();d->httpPage->backendApiSession()->cancel();d->httpPage->authenticationSession()->cancel();}
    if(d->webSocketPage)d->webSocketPage->session()->cancel();
    if(d->workflowPage)d->workflowPage->runner()->stop();
    d->saveCurrentTabState();
    for(auto& tab:d->sessionTabs){
        if(tab.parkedController){tab.parkedController->stopPeriodic();tab.parkedController->stopRecording();tab.parkedController->stop();}
        if(tab.c){tab.c->stopPeriodic();tab.c->stopRecording();tab.c->stop();}
    }
    if(d->parkedController)d->parkedController->stop();
    d->c->stopPeriodic();d->c->stopRecording();d->c->stop();
    QMainWindow::closeEvent(event);
}
}
