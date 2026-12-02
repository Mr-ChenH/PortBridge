#include "port_bridge_page.hpp"
#include "byte_text_preview.hpp"
#include "design_widgets.hpp"
#include "soft_ui.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <deque>

namespace portbridge {
namespace {
QString fromStdStr(const std::string& s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
QString transportShort(TransportKind k) {
    switch (k) {
    case TransportKind::Serial: return QStringLiteral("串口");
    case TransportKind::TcpClient: return QStringLiteral("TCP 客户端");
    case TransportKind::TcpServer: return QStringLiteral("TCP 服务端");
    case TransportKind::Udp: return QStringLiteral("UDP");
    }
    return {};
}
QString profileBrief(const ConnectionConfig& p) {
    if (p.kind == TransportKind::Serial)
        return QStringLiteral("%1 · %2 (%3 baud)").arg(fromStdStr(p.name), p.serialPort.empty() ? QStringLiteral("未选端口") : fromStdStr(p.serialPort)).arg(p.baudRate);
    if (p.kind == TransportKind::TcpClient)
        return QStringLiteral("%1 · TCP → %2:%3").arg(fromStdStr(p.name), fromStdStr(p.remoteAddress)).arg(p.remotePort);
    if (p.kind == TransportKind::TcpServer)
        return QStringLiteral("%1 · 监听 %2:%3").arg(fromStdStr(p.name), fromStdStr(p.localAddress)).arg(p.localPort);
    return QStringLiteral("%1 · UDP %2:%3 → %4:%5").arg(fromStdStr(p.name), fromStdStr(p.localAddress)).arg(p.localPort).arg(fromStdStr(p.remoteAddress)).arg(p.remotePort);
}
QString formatBytesCount(std::uint64_t b) {
    if (b < 1024) return QStringLiteral("%1 B").arg(b);
    if (b < 1024 * 1024) return QStringLiteral("%1 KiB").arg(double(b) / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 MiB").arg(double(b) / (1024.0 * 1024.0), 0, 'f', 2);
}
QString hexPreview(const SharedBytes& bytes, int maxBytes = 48) {
    if (!bytes || bytes->empty()) return {};
    const int n = std::min<int>(int(bytes->size()), maxBytes);
    QString out = QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(bytes->data()), n).toHex(' ').toUpper());
    if (int(bytes->size()) > maxBytes) out += QStringLiteral(" …");
    return out;
}
} // namespace

struct PortBridgePage::Impl {
    PortBridgePage* q = nullptr;
    PortBridgeRouter* router = nullptr;
    ProfilesProvider profilesProvider;
    ActiveSessionsProvider sessionsProvider;
    bool dark = false;

    QComboBox* modeCombo = nullptr;
    QComboBox* sideACombo = nullptr;
    QComboBox* sideBCombo = nullptr;
    QComboBox* directionCombo = nullptr;
    QPushButton* swapButton = nullptr;
    QPushButton* toggleButton = nullptr;
    QPushButton* refreshButton = nullptr;
    QLabel* stateBadge = nullptr;
    QLabel* routeSummary = nullptr;
    QLabel* sideADetail = nullptr;
    QLabel* sideBDetail = nullptr;
    QLabel* errorBanner = nullptr;

    QLabel* aToBMetric = nullptr;
    QLabel* bToAMetric = nullptr;
    QLabel* droppedMetric = nullptr;
    QCheckBox* autoScroll = nullptr;
    QPushButton* clearLogBtn = nullptr;
    QPushButton* resetStatsBtn = nullptr;

    QTableWidget* table = nullptr;
    QPlainTextEdit* hexView = nullptr;
    QPlainTextEdit* textView = nullptr;
    QLabel* inspectorMeta = nullptr;
    std::deque<BridgeLogRecord> retained;

    explicit Impl(PortBridgePage* owner) : q(owner), router(new PortBridgeRouter(owner)) {
        q->setObjectName("portBridgePage");
        auto* root = new QVBoxLayout(q);
        root->setContentsMargins(18, 14, 18, 14);
        root->setSpacing(10);

        // 1. Top Configuration Panel
        auto* configCard = new design::soft::Panel(q);
        configCard->setObjectName("bridgeConfigCard");
        auto* cardLayout = new QVBoxLayout(configCard);
        cardLayout->setContentsMargins(16, 12, 16, 12);
        cardLayout->setSpacing(10);

        auto* topRow = new QHBoxLayout;
        topRow->setSpacing(8);
        auto* heading = new QLabel(QStringLiteral("端口透明桥接（PortBridge）"));
        heading->setFont(design::font(15, false, true));
        topRow->addWidget(heading);

        stateBadge = new QLabel(QStringLiteral("未启动"));
        stateBadge->setObjectName("bridgeStateBadge");
        stateBadge->setFixedHeight(22);
        topRow->addWidget(stateBadge);

        routeSummary = new QLabel(QStringLiteral("支持 串口 ↔ TCP / UDP、TCP ↔ UDP 或双串口实时透明转发"));
        routeSummary->setObjectName("bridgeRouteSummary");
        routeSummary->setProperty("muted", true);
        routeSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        topRow->addWidget(routeSummary, 1);

        auto* modeLabel = new QLabel(QStringLiteral("桥接来源"));
        modeLabel->setProperty("small", true);
        modeLabel->setProperty("muted", true);
        topRow->addWidget(modeLabel);

        modeCombo = new QComboBox;
        modeCombo->setObjectName("bridgeSourceMode");
        modeCombo->addItem(QStringLiteral("独立方案（自动启停双端）"));
        modeCombo->addItem(QStringLiteral("附着已连接会话（零中断）"));
        modeCombo->setMinimumWidth(190);
        topRow->addWidget(modeCombo);

        refreshButton = new QPushButton(QStringLiteral("刷新端点"));
        refreshButton->setObjectName("bridgeRefreshEndpoints");
        refreshButton->setProperty("textAction", true);
        topRow->addWidget(refreshButton);

        toggleButton = new QPushButton(QStringLiteral("启动桥接"));
        toggleButton->setObjectName("bridgeToggleButton");
        toggleButton->setProperty("primary", true);
        toggleButton->setMinimumWidth(104);
        topRow->addWidget(toggleButton);
        cardLayout->addLayout(topRow);

        // Endpoint A <-> Direction <-> Endpoint B
        auto* endpointsRow = new QHBoxLayout;
        endpointsRow->setSpacing(12);

        auto makeSideBox = [&](const QString& title, QComboBox*& comboOut, QLabel*& detailOut, const char* objName) {
            auto* box = new QFrame;
            box->setObjectName(QString::fromLatin1(objName) + "Box");
            auto* bl = new QVBoxLayout(box);
            bl->setContentsMargins(12, 8, 12, 8);
            bl->setSpacing(5);
            auto* cap = new QLabel(title);
            cap->setProperty("sectionHeading", true);
            bl->addWidget(cap);
            comboOut = new QComboBox;
            comboOut->setObjectName(objName);
            comboOut->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            bl->addWidget(comboOut);
            detailOut = new QLabel(QStringLiteral("待选择端点"));
            detailOut->setProperty("small", true);
            detailOut->setProperty("muted", true);
            detailOut->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            bl->addWidget(detailOut);
            return box;
        };

        endpointsRow->addWidget(makeSideBox(QStringLiteral("端点 A（Side A）"), sideACombo, sideADetail, "bridgeSideACombo"), 1);

        auto* centerCol = new QVBoxLayout;
        centerCol->setContentsMargins(4, 8, 4, 8);
        centerCol->setSpacing(6);
        auto* dirCap = new QLabel(QStringLiteral("转发方向"));
        dirCap->setAlignment(Qt::AlignCenter);
        dirCap->setProperty("small", true);
        dirCap->setProperty("muted", true);
        centerCol->addWidget(dirCap);
        directionCombo = new QComboBox;
        directionCombo->setObjectName("bridgeDirectionCombo");
        directionCombo->addItem(QStringLiteral("双向透传  A ↔ B"));
        directionCombo->addItem(QStringLiteral("单向转发  A → B"));
        directionCombo->addItem(QStringLiteral("单向转发  B → A"));
        directionCombo->setMinimumWidth(148);
        centerCol->addWidget(directionCombo);
        swapButton = new QPushButton(QStringLiteral("⇄ 互换 A / B"));
        swapButton->setObjectName("bridgeSwapButton");
        swapButton->setProperty("textAction", true);
        centerCol->addWidget(swapButton, 0, Qt::AlignHCenter);
        endpointsRow->addLayout(centerCol);

        endpointsRow->addWidget(makeSideBox(QStringLiteral("端点 B（Side B）"), sideBCombo, sideBDetail, "bridgeSideBCombo"), 1);
        cardLayout->addLayout(endpointsRow);

        errorBanner = new QLabel;
        errorBanner->setObjectName("bridgeErrorLabel");
        errorBanner->setProperty("error", true);
        errorBanner->setWordWrap(true);
        errorBanner->hide();
        cardLayout->addWidget(errorBanner);
        root->addWidget(configCard);

        // 2. Telemetry & Toolbar Strip
        auto* statsBar = new QWidget;
        statsBar->setObjectName("bridgeStatsBar");
        auto* statsRow = new QHBoxLayout(statsBar);
        statsRow->setContentsMargins(6, 2, 6, 2);
        statsRow->setSpacing(16);

        aToBMetric = new QLabel(QStringLiteral("A → B：0 帧 · 0 B"));
        aToBMetric->setObjectName("bridgeAToBMetric");
        aToBMetric->setFont(design::font(12, true));
        bToAMetric = new QLabel(QStringLiteral("B → A：0 帧 · 0 B"));
        bToAMetric->setObjectName("bridgeBToAMetric");
        bToAMetric->setFont(design::font(12, true));
        droppedMetric = new QLabel(QStringLiteral("未投递：0 帧"));
        droppedMetric->setObjectName("bridgeDroppedMetric");
        droppedMetric->setProperty("muted", true);
        droppedMetric->setFont(design::font(12, true));

        statsRow->addWidget(aToBMetric);
        statsRow->addWidget(bToAMetric);
        statsRow->addWidget(droppedMetric);
        statsRow->addStretch(1);

        autoScroll = new QCheckBox(QStringLiteral("自动滚动"));
        autoScroll->setObjectName("bridgeAutoScroll");
        autoScroll->setChecked(true);
        statsRow->addWidget(autoScroll);

        resetStatsBtn = new QPushButton(QStringLiteral("重置统计"));
        resetStatsBtn->setObjectName("bridgeResetStats");
        resetStatsBtn->setProperty("textAction", true);
        statsRow->addWidget(resetStatsBtn);

        clearLogBtn = new QPushButton(QStringLiteral("清空流水"));
        clearLogBtn->setObjectName("bridgeClearLog");
        clearLogBtn->setProperty("textAction", true);
        statsRow->addWidget(clearLogBtn);
        root->addWidget(statsBar);

        // 3. Live Traffic Table + Frame Inspector Splitter
        auto* split = new QSplitter(Qt::Horizontal, q);
        split->setObjectName("bridgeTrafficSplitter");
        split->setChildrenCollapsible(false);

        table = new QTableWidget(0, 6, split);
        table->setObjectName("bridgeTrafficTable");
        table->setHorizontalHeaderLabels({
            QStringLiteral("#"), QStringLiteral("时间"), QStringLiteral("方向"),
            QStringLiteral("状态"), QStringLiteral("字节"), QStringLiteral("转发路由与载荷预览")
        });
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(26);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setShowGrid(false);
        table->horizontalHeader()->setStretchLastSection(true);
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        table->setColumnWidth(0, 52);
        table->setColumnWidth(1, 96);
        table->setColumnWidth(2, 68);
        table->setColumnWidth(3, 68);
        table->setColumnWidth(4, 68);

        auto* inspectCard = new design::soft::Panel(split);
        inspectCard->setObjectName("bridgeInspectorCard");
        auto* il = new QVBoxLayout(inspectCard);
        il->setContentsMargins(12, 10, 12, 10);
        il->setSpacing(6);
        auto* inspectTitle = new QLabel(QStringLiteral("桥接帧详情"));
        inspectTitle->setProperty("sectionHeading", true);
        il->addWidget(inspectTitle);
        inspectorMeta = new QLabel(QStringLiteral("点击左侧转发记录查看完整 HEX 与文本解码"));
        inspectorMeta->setProperty("small", true);
        inspectorMeta->setProperty("muted", true);
        inspectorMeta->setWordWrap(true);
        il->addWidget(inspectorMeta);

        auto* hexCap = new QLabel(QStringLiteral("原始 HEX"));
        hexCap->setProperty("small", true);
        il->addWidget(hexCap);
        hexView = new QPlainTextEdit;
        hexView->setObjectName("bridgeHexInspector");
        hexView->setReadOnly(true);
        hexView->setFont(design::font(12, true));
        il->addWidget(hexView, 1);

        auto* txtCap = new QLabel(QStringLiteral("UTF-8 / GBK 文本预览"));
        txtCap->setProperty("small", true);
        il->addWidget(txtCap);
        textView = new QPlainTextEdit;
        textView->setObjectName("bridgeTextInspector");
        textView->setReadOnly(true);
        textView->setFont(design::font(12, true));
        il->addWidget(textView, 1);

        split->addWidget(table);
        split->addWidget(inspectCard);
        split->setStretchFactor(0, 3);
        split->setStretchFactor(1, 1);
        split->setSizes({860, 320});
        root->addWidget(split, 1);

        // Connections
        QObject::connect(modeCombo, &QComboBox::currentIndexChanged, q, [this] { populateEndpoints(); updateUi(); });
        QObject::connect(refreshButton, &QPushButton::clicked, q, [this] { populateEndpoints(); updateUi(); });
        QObject::connect(sideACombo, &QComboBox::currentIndexChanged, q, [this] { updateEndpointHints(); });
        QObject::connect(sideBCombo, &QComboBox::currentIndexChanged, q, [this] { updateEndpointHints(); });
        QObject::connect(directionCombo, &QComboBox::currentIndexChanged, q, [this](int idx) {
            router->setDirection(idx == 1 ? BridgeDirection::AToB : idx == 2 ? BridgeDirection::BToA : BridgeDirection::Bidirectional);
            updateUi();
        });
        QObject::connect(swapButton, &QPushButton::clicked, q, [this] {
            if (router->active()) return;
            const int a = sideACombo->currentIndex();
            const int b = sideBCombo->currentIndex();
            sideACombo->setCurrentIndex(b);
            sideBCombo->setCurrentIndex(a);
            updateEndpointHints();
        });
        QObject::connect(toggleButton, &QPushButton::clicked, q, [this] { toggleBridge(); });
        QObject::connect(resetStatsBtn, &QPushButton::clicked, q, [this] { router->resetStatistics(); updateStats(); });
        QObject::connect(clearLogBtn, &QPushButton::clicked, q, [this] {
            router->clearLog();
            retained.clear();
            table->setRowCount(0);
            hexView->clear();
            textView->clear();
            inspectorMeta->setText(QStringLiteral("点击左侧转发记录查看完整 HEX 与文本解码"));
        });
        QObject::connect(table, &QTableWidget::itemSelectionChanged, q, [this] { inspectSelectedRow(); });

        QObject::connect(router, &PortBridgeRouter::stateChanged, q, [this] { updateUi(); emit q->stateChanged(); });
        QObject::connect(router, &PortBridgeRouter::trafficChanged, q, [this] { drainLogs(); updateStats(); });
        QObject::connect(router, &PortBridgeRouter::errorOccurred, q, [this](const QString& msg) {
            errorBanner->setText(msg);
            errorBanner->setVisible(!msg.isEmpty());
        });
    }

    BridgeDirection selectedDirection() const {
        const int idx = directionCombo->currentIndex();
        return idx == 1 ? BridgeDirection::AToB : idx == 2 ? BridgeDirection::BToA : BridgeDirection::Bidirectional;
    }

    void populateEndpoints() {
        if (router->active()) return;
        const int prevA = sideACombo->currentIndex();
        const int prevB = sideBCombo->currentIndex();
        const QSignalBlocker blockA(sideACombo), blockB(sideBCombo);
        sideACombo->clear();
        sideBCombo->clear();

        if (modeCombo->currentIndex() == 0) {
            const auto profiles = profilesProvider ? profilesProvider() : QVector<ConnectionConfig>{};
            for (int i = 0; i < profiles.size(); ++i) {
                const auto text = profileBrief(profiles[i]);
                sideACombo->addItem(text, i);
                sideBCombo->addItem(text, i);
            }
        } else {
            const auto sessions = sessionsProvider ? sessionsProvider() : QVector<QPair<QString, SessionController*>>{};
            for (int i = 0; i < sessions.size(); ++i) {
                sideACombo->addItem(sessions[i].first, i);
                sideBCombo->addItem(sessions[i].first, i);
            }
        }
        if (sideACombo->count() > 0)
            sideACombo->setCurrentIndex(std::clamp(prevA >= 0 ? prevA : 0, 0, sideACombo->count() - 1));
        if (sideBCombo->count() > 0) {
            const int defB = sideBCombo->count() > 1 ? 1 : 0;
            sideBCombo->setCurrentIndex(std::clamp(prevB >= 0 ? prevB : defB, 0, sideBCombo->count() - 1));
        }
        updateEndpointHints();
    }

    void updateEndpointHints() {
        if (router->active()) {
            auto* a = router->sideA();
            auto* b = router->sideB();
            sideADetail->setText(a ? QStringLiteral("%1 · %2").arg(transportShort(a->config().kind), a->connected() ? QStringLiteral("已就绪") : a->statusText()) : QStringLiteral("未绑定"));
            sideBDetail->setText(b ? QStringLiteral("%1 · %2").arg(transportShort(b->config().kind), b->connected() ? QStringLiteral("已就绪") : b->statusText()) : QStringLiteral("未绑定"));
            return;
        }
        if (modeCombo->currentIndex() == 0) {
            const auto profiles = profilesProvider ? profilesProvider() : QVector<ConnectionConfig>{};
            const int ia = sideACombo->currentIndex();
            const int ib = sideBCombo->currentIndex();
            sideADetail->setText((ia >= 0 && ia < profiles.size()) ? QStringLiteral("独立实例：%1").arg(profileBrief(profiles[ia])) : QStringLiteral("无可用连接方案"));
            sideBDetail->setText((ib >= 0 && ib < profiles.size()) ? QStringLiteral("独立实例：%1").arg(profileBrief(profiles[ib])) : QStringLiteral("无可用连接方案"));
        } else {
            const auto sessions = sessionsProvider ? sessionsProvider() : QVector<QPair<QString, SessionController*>>{};
            const int ia = sideACombo->currentIndex();
            const int ib = sideBCombo->currentIndex();
            sideADetail->setText((ia >= 0 && ia < sessions.size()) ? QStringLiteral("实时附着：%1").arg(sessions[ia].first) : QStringLiteral("请先在“通信调试”建立至少 2 个活动会话标签"));
            sideBDetail->setText((ib >= 0 && ib < sessions.size()) ? QStringLiteral("实时附着：%1").arg(sessions[ib].first) : QStringLiteral("请先在“通信调试”建立至少 2 个活动会话标签"));
        }
    }

    void toggleBridge() {
        if (router->active()) {
            router->stop();
            errorBanner->hide();
            updateUi();
            return;
        }
        errorBanner->hide();
        QString err;
        bool ok = false;
        if (modeCombo->currentIndex() == 0) {
            const auto profiles = profilesProvider ? profilesProvider() : QVector<ConnectionConfig>{};
            const int ia = sideACombo->currentIndex();
            const int ib = sideBCombo->currentIndex();
            if (ia < 0 || ia >= profiles.size() || ib < 0 || ib >= profiles.size()) {
                err = QStringLiteral("请先选择有效的端点 A 与端点 B 方案。");
            } else {
                ok = router->startOwned(profiles[ia], profiles[ib], selectedDirection(), &err);
            }
        } else {
            const auto sessions = sessionsProvider ? sessionsProvider() : QVector<QPair<QString, SessionController*>>{};
            const int ia = sideACombo->currentIndex();
            const int ib = sideBCombo->currentIndex();
            if (ia < 0 || ia >= sessions.size() || ib < 0 || ib >= sessions.size()) {
                err = QStringLiteral("当前没有足够的已连接会话；请在“通信调试”开启两个会话标签，或切换为“独立方案”模式。");
            } else {
                ok = router->startAttached(sessions[ia].second, sessions[ib].second, selectedDirection(), &err);
            }
        }
        if (!ok) {
            errorBanner->setText(err);
            errorBanner->show();
        }
        updateUi();
    }

    void drainLogs() {
        const auto batch = router->takeLogRecords();
        if (batch.empty()) return;
        const QColor aColor(dark ? "#68ED9D" : "#116B35");
        const QColor bColor(dark ? "#93C5FD" : "#1D4ED8");
        const QColor warnColor(dark ? "#FF9F0A" : "#A05A00");
        for (const auto& item : batch) {
            if (retained.size() >= 1000) {
                retained.pop_front();
                if (table->rowCount() > 0) table->removeRow(0);
            }
            const int row = table->rowCount();
            table->insertRow(row);
            retained.push_back(item);
            const auto ts = QDateTime::fromMSecsSinceEpoch(qint64(item.timestampUs / 1000)).toString("hh:mm:ss.zzz");
            const auto len = item.payload ? item.payload->size() : 0;
            auto cell = [](const QString& text) {
                auto* it = new QTableWidgetItem(text);
                it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                return it;
            };
            table->setItem(row, 0, cell(QString::number(item.sequence)));
            table->setItem(row, 1, cell(ts));
            auto* dirItem = cell(item.aToB ? QStringLiteral("A → B") : QStringLiteral("B → A"));
            dirItem->setForeground(item.aToB ? aColor : bColor);
            table->setItem(row, 2, dirItem);
            auto* stItem = cell(item.delivered ? QStringLiteral("已转发") : QStringLiteral("未投递"));
            if (!item.delivered) stItem->setForeground(warnColor);
            table->setItem(row, 3, stItem);
            table->setItem(row, 4, cell(QString::number(len)));
            table->setItem(row, 5, cell(item.routeSummary + QStringLiteral("  |  ") + hexPreview(item.payload)));
        }
        if (autoScroll->isChecked()) table->scrollToBottom();
    }

    void inspectSelectedRow() {
        const int row = table->currentRow();
        if (row < 0 || row >= int(retained.size())) {
            hexView->clear();
            textView->clear();
            return;
        }
        const auto& rec = retained[std::size_t(row)];
        const QByteArray raw = rec.payload
            ? QByteArray(reinterpret_cast<const char*>(rec.payload->data()), qsizetype(rec.payload->size()))
            : QByteArray();
        inspectorMeta->setText(QStringLiteral("#%1 · %2 · %3 B · %4")
            .arg(rec.sequence)
            .arg(rec.aToB ? QStringLiteral("A → B") : QStringLiteral("B → A"))
            .arg(raw.size())
            .arg(rec.routeSummary));
        hexView->setPlainText(QString::fromLatin1(raw.left(4096).toHex(' ').toUpper()));
        const auto utf8Page = byteTextPage(QByteArrayView(raw), 0, std::min<int>(4096, int(raw.size())));
        if (!utf8Page.invalidUtf8) {
            textView->setPlainText(utf8Page.text);
        } else {
            const auto gbkPage = gbkTextPage(QByteArrayView(raw), 0, std::min<int>(4096, int(raw.size())));
            textView->setPlainText(gbkPage.text);
        }
    }

    void updateStats() {
        const auto s = router->statistics();
        aToBMetric->setText(QStringLiteral("A → B：%1 帧 · %2").arg(s.aToBFrames).arg(formatBytesCount(s.aToBBytes)));
        bToAMetric->setText(QStringLiteral("B → A：%1 帧 · %2").arg(s.bToAFrames).arg(formatBytesCount(s.bToABytes)));
        droppedMetric->setText(QStringLiteral("未投递：%1 帧").arg(s.droppedFrames));
    }

    void updateUi() {
        const bool on = router->active();
        modeCombo->setEnabled(!on);
        sideACombo->setEnabled(!on);
        sideBCombo->setEnabled(!on);
        swapButton->setEnabled(!on);
        refreshButton->setEnabled(!on);
        toggleButton->setText(on ? QStringLiteral("停止桥接") : QStringLiteral("启动桥接"));
        stateBadge->setText(on ? QStringLiteral("● 桥接运行中") : QStringLiteral("未启动"));
        const auto c = design::soft::colors(dark);
        stateBadge->setStyleSheet(QStringLiteral(
            "padding:2px 8px;border-radius:10px;font-size:12px;font-weight:600;background:%1;color:%2;")
            .arg(on ? (dark ? "#163826" : "#DCFCE7") : c.raised.name(),
                 on ? (dark ? "#6EE7B7" : "#15803D") : c.muted.name()));
        routeSummary->setText(on ? router->statusSummary()
                                 : QStringLiteral("支持 串口 ↔ TCP / UDP、TCP ↔ UDP 或双串口实时透明转发"));
        updateEndpointHints();
        updateStats();
    }
};

PortBridgePage::PortBridgePage(QWidget* parent) : QWidget(parent), d(std::make_unique<Impl>(this)) {}
PortBridgePage::~PortBridgePage() = default;

void PortBridgePage::setProfilesProvider(ProfilesProvider provider) {
    d->profilesProvider = std::move(provider);
    d->populateEndpoints();
}

void PortBridgePage::setActiveSessionsProvider(ActiveSessionsProvider provider) {
    d->sessionsProvider = std::move(provider);
    d->populateEndpoints();
}

void PortBridgePage::refreshEndpoints() {
    d->populateEndpoints();
    d->updateUi();
}

void PortBridgePage::setDarkTheme(bool dark) {
    d->dark = dark;
    const auto c = design::soft::colors(dark);
    const QString boxCss = QStringLiteral(
        "QFrame#bridgeSideAComboBox, QFrame#bridgeSideBComboBox {"
        "background:%1;border:1px solid %2;border-radius:10px;}"
        "QTableWidget#bridgeTrafficTable {background:%3;color:%4;border:1px solid %2;border-radius:10px;}")
        .arg(c.raised.name(), c.border.name(), c.surface.name(), c.ink.name());
    setStyleSheet(boxCss);
    d->updateUi();
}

PortBridgeRouter* PortBridgePage::router() const { return d->router; }
bool PortBridgePage::active() const { return d->router->active(); }
void PortBridgePage::stopBridge() { d->router->stop(); }
QString PortBridgePage::summary() const { return d->router->statusSummary(); }

} // namespace portbridge
