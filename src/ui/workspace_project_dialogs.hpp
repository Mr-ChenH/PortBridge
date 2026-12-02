#pragma once
#include "design_widgets.hpp"
#include "portbridge/workspace_project.hpp"
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSerialPortInfo>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace portbridge::projectUi {

class ProjectModeCard final : public QPushButton {
    QString title_;
    QString detail_;
    design::Icon icon_;

  public:
    ProjectModeCard(QString title, QString detail, design::Icon icon, QWidget *parent = nullptr)
        : QPushButton(parent), title_(std::move(title)), detail_(std::move(detail)), icon_(icon) {
        setText(title_);
        setProperty("softCustomPaint", true);
        setAccessibleName(title_ + QStringLiteral("，") + detail_);
        setToolTip(detail_);
        setCheckable(true);
        setAutoDefault(false);
        setFixedHeight(74);
        setMinimumWidth(210);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setStyleSheet(QStringLiteral("QPushButton{min-height:74px;max-height:74px;padding:0;border:0;}"));
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        const bool dark = window()->property("darkTheme").toBool();
        const auto theme = design::soft::colors(dark);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        design::soft::surface(p, rect(), dark, isChecked() || isDown(), underMouse() ? 1 : 0,
                              false, hasFocus() || isChecked(), 16, 9);
        design::drawIcon(p, QRectF(14, 15, 20, 20), icon_, isChecked() ? theme.accent : theme.muted);
        const int titleWidth = std::max(60, width() - 68);
        p.setPen(theme.ink);
        p.setFont(design::font(13, false, true));
        p.drawText(QRect(42, 12, titleWidth, 22), Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(title_, Qt::ElideRight, titleWidth));
        p.setFont(design::font(11));
        p.setPen(theme.muted);
        p.drawText(QRect(14, 42, std::max(60, width() - 28), 20), Qt::AlignVCenter | Qt::AlignLeft,
                   p.fontMetrics().elidedText(detail_, Qt::ElideRight, std::max(60, width() - 28)));
        if (isChecked())
            design::drawIcon(p, QRectF(width() - 28, 16, 15, 15), design::Icon::Check, theme.accent);
    }
};

inline QString dialogStyleSheet(bool dark) {
    const auto theme = design::soft::colors(dark);
    const QString bg = dark ? QStringLiteral("#101719") : QStringLiteral("#f4f7f7");
    const QString card = theme.surface.name();
    const QString side = theme.side.name();
    const QString ink = theme.ink.name();
    const QString muted = theme.muted.name();
    const QString border = theme.border.name();
    const QString accent = theme.accent.name();
    const QString accentInk = theme.accentInk.name();
    const QString err = theme.error.name();
    return design::soft::restyle(
               QStringLiteral(
                   "QDialog { background:%1; color:%2; } "
                   "QDialog QWidget { color:%2; font-size:13px; } "
                   "QLabel { background:transparent; color:%2; } "
                   "QLabel[muted=\"true\"] { color:%4; font-size:12px; } "
                   "QLabel[dialogHeading=\"true\"] { font-size:19px; font-weight:600; } "
                   "QLabel[sectionTitle=\"true\"] { font-size:13px; font-weight:600; color:%2; } "
                   "QLabel[error=\"true\"] { color:%8; font-size:12px; } "
                   "QFrame[cardBox=\"true\"], QWidget[cardBox=\"true\"] { background:%3; border:1px solid %5; border-radius:7px; } "
                   "QWidget[channelRow=\"true\"] { background:%9; border:1px solid %5; border-radius:6px; } "
                   "QLineEdit, QComboBox, QSpinBox, QListWidget, QTableWidget { "
                   "  background:%3; color:%2; border:1px solid %5; border-radius:5px; padding:4px 8px; min-height:22px; "
                   "  placeholder-text-color:%4; selection-background-color:%6; selection-color:%7; "
                   "} "
                   "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QListWidget:focus { border:1px solid %6; } "
                   "QListWidget::item { padding:6px 8px; border-bottom:1px solid %5; } "
                   "QCheckBox { spacing:6px; } "
                   "QCheckBox::indicator, QListWidget::indicator { width:15px; height:15px; border:1px solid %4; border-radius:3px; background:%9; } "
                   "QCheckBox::indicator:checked, QListWidget::indicator:checked { background:%6; border-color:%6; } "
                   "QPushButton { background:%3; color:%2; border:1px solid %5; border-radius:5px; padding:5px 12px; min-height:22px; } "
                   "QPushButton:hover { border-color:%6; } "
                   "QPushButton[primary=\"true\"] { background:%6; color:%7; border-color:%6; font-weight:600; padding:6px 18px; } "
                   "QPushButton[quiet=\"true\"] { background:transparent; border:1px solid transparent; color:%4; padding:4px 8px; } "
                   "QPushButton[quiet=\"true\"]:hover { color:%2; border-color:%5; background:%3; } "
                   "QHeaderView::section { background:%9; color:%4; border:0; border-bottom:1px solid %5; padding:6px; font-size:12px; } "
                   "QScrollArea { border:0; background:transparent; } "
                   "QScrollArea > QWidget > QWidget { background:transparent; }")
                   .arg(bg, ink, card, muted, border, accent, accentInk, err, side),
               dark) +
           design::soft::chrome(dark);
}

inline void populateSerialPortCombo(QComboBox *combo, const QString &preferred = {}) {
    const QString keep = !preferred.isEmpty() ? preferred : combo->currentText().trimmed();
    combo->clear();
    const auto ports = QSerialPortInfo::availablePorts();
    for (const auto &p : ports) {
        const QString desc = p.description().trimmed();
        combo->addItem(p.portName(), p.portName());
        const int idx = combo->count() - 1;
        if (!desc.isEmpty())
            combo->setItemData(idx, QStringLiteral("%1 · %2").arg(p.portName(), desc), Qt::ToolTipRole);
    }
    if (combo->count() == 0) {
        for (const auto &fallback : {QStringLiteral("COM3"), QStringLiteral("COM4"), QStringLiteral("COM5"), QStringLiteral("COM1")})
            combo->addItem(fallback, fallback);
    }
    if (!keep.isEmpty()) {
        const int found = combo->findText(keep);
        if (found >= 0)
            combo->setCurrentIndex(found);
        else
            combo->setCurrentText(keep);
    }
}

inline std::optional<WorkspaceProjectInfo> showNewProjectWizard(
    QWidget *parent,
    QString *errorOut = nullptr,
    std::function<LiveWorkspaceStateInput()> liveStateProvider = {},
    int initialMode = 0) {

    const bool dark = parent ? parent->window()->property("darkTheme").toBool() : true;
    QDialog dialog(parent);
    dialog.setObjectName("newWorkspaceProjectDialog");
    dialog.setProperty("darkTheme", dark);
    dialog.setFont(design::font(13));
    dialog.setPalette(design::textPalette(dialog.palette(), dark));
    design::soft::enable(&dialog, dark);
    dialog.setStyleSheet(dialogStyleSheet(dark));
    dialog.setWindowTitle(QStringLiteral("新建联调工程"));
    dialog.setMinimumSize(800, 640);
    dialog.resize(920, 705);

    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(22, 18, 22, 16);
    root->setSpacing(12);

    // 1. Header
    auto *headCol = new QVBoxLayout;
    headCol->setSpacing(3);
    auto *heading = new QLabel(QStringLiteral("创建联调工程"));
    heading->setObjectName("newProjectDialogTitle");
    heading->setProperty("dialogHeading", true);
    auto *subtitle = new QLabel(QStringLiteral(
        "把项目的串口/网口参数、多会话标签页、GBK/CRC 校验规则、快捷指令与自动化工作流组织在同一工程下，切换项目无需重复配置。"));
    subtitle->setProperty("muted", true);
    subtitle->setWordWrap(true);
    headCol->addWidget(heading);
    headCol->addWidget(subtitle);
    root->addLayout(headCol);

    // 2. Three Mode Selector Cards
    auto *modeRow = new QHBoxLayout;
    modeRow->setSpacing(10);
    auto *cardCustom = new ProjectModeCard(
        QStringLiteral("自定义通道与流程"),
        QStringLiteral("按硬件自由添加多路串口/TCP/UDP与流程"),
        design::Icon::Chip, &dialog);
    cardCustom->setObjectName("projectModeCustom");

    auto *cardBlueprint = new ProjectModeCard(
        QStringLiteral("行业场景预设"),
        QStringLiteral("6 大工控/MCU/AT/网关模板一键配齐"),
        design::Icon::Workflow, &dialog);
    cardBlueprint->setObjectName("projectModeBlueprint");

    auto *cardSnapshot = new ProjectModeCard(
        QStringLiteral("沉淀当前工作台现场"),
        QStringLiteral("将当前已配好的连接、标签与指令存为新工程"),
        design::Icon::Save, &dialog);
    cardSnapshot->setObjectName("projectModeSnapshot");

    std::array<ProjectModeCard *, 3> modeCards{cardCustom, cardBlueprint, cardSnapshot};
    for (auto *c : modeCards)
        modeRow->addWidget(c, 1);
    root->addLayout(modeRow);

    // 3. Project Identity Row (Name + Description)
    auto *identityBox = new QFrame(&dialog);
    identityBox->setProperty("cardBox", true);
    auto *idLayout = new QGridLayout(identityBox);
    idLayout->setContentsMargins(14, 10, 14, 10);
    idLayout->setHorizontalSpacing(12);
    idLayout->setVerticalSpacing(6);

    auto *nameLabel = new QLabel(QStringLiteral("工程名称 *"));
    nameLabel->setProperty("sectionTitle", true);
    auto *nameEdit = new QLineEdit(QStringLiteral("新设备联调工程"));
    nameEdit->setObjectName("newProjectName");
    nameEdit->setMaxLength(128);
    nameEdit->setPlaceholderText(QStringLiteral("例如：温控主板 V2.1、产线 RS485 工装、边缘网关联调"));

    auto *descLabel = new QLabel(QStringLiteral("项目备注"));
    descLabel->setProperty("sectionTitle", true);
    auto *descEdit = new QLineEdit;
    descEdit->setObjectName("newProjectDescription");
    descEdit->setPlaceholderText(QStringLiteral("可选：记录芯片平台、接口定义、波特率或固件版本"));

    idLayout->addWidget(nameLabel, 0, 0);
    idLayout->addWidget(nameEdit, 0, 1);
    idLayout->addWidget(descLabel, 0, 2);
    idLayout->addWidget(descEdit, 0, 3);
    idLayout->setColumnStretch(1, 5);
    idLayout->setColumnStretch(3, 6);
    root->addWidget(identityBox);

    bool userEditedName = false;
    QObject::connect(nameEdit, &QLineEdit::textEdited, &dialog, [&] { userEditedName = true; });
    const auto existingProjects = listWorkspaceProjects();
    auto suggestUniqueName = [&](const QString &base) {
        QString candidate = base.trimmed().isEmpty() ? QStringLiteral("新设备联调工程") : base.trimmed();
        auto exists = [&](const QString &n) {
            for (const auto &p : existingProjects)
                if (p.name.compare(n, Qt::CaseInsensitive) == 0) return true;
            return false;
        };
        if (!exists(candidate)) return candidate;
        int seq = 2;
        while (exists(QStringLiteral("%1 (%2)").arg(candidate).arg(seq))) ++seq;
        return QStringLiteral("%1 (%2)").arg(candidate).arg(seq);
    };
    nameEdit->setText(suggestUniqueName(QStringLiteral("新设备联调工程")));

    // 4. Stacked Pages for the 3 Creation Modes
    auto *modeStack = new QStackedWidget(&dialog);
    modeStack->setObjectName("newProjectModeStack");

    // =========================================================================
    // PAGE 0: Custom Multi-Channel & Workflow Builder
    // =========================================================================
    auto *customPage = new QWidget;
    auto *customRow = new QHBoxLayout(customPage);
    customRow->setContentsMargins(0, 0, 0, 0);
    customRow->setSpacing(12);

    // Left (58%): Interactive Multi-Channel List
    auto *chBox = new QFrame;
    chBox->setProperty("cardBox", true);
    auto *chLayout = new QVBoxLayout(chBox);
    chLayout->setContentsMargins(12, 10, 12, 10);
    chLayout->setSpacing(8);

    auto *chHead = new QHBoxLayout;
    auto *chTitle = new QLabel(QStringLiteral("1. 组装项目通信通道（支持多路并发标签页）"));
    chTitle->setProperty("sectionTitle", true);
    chHead->addWidget(chTitle, 1);
    auto *refreshPortsBtn = new QPushButton(QStringLiteral("刷新串口"));
    refreshPortsBtn->setObjectName("newProjectRefreshPorts");
    refreshPortsBtn->setProperty("quiet", true);
    chHead->addWidget(refreshPortsBtn);
    chLayout->addLayout(chHead);

    auto *addBar = new QHBoxLayout;
    addBar->setSpacing(6);
    auto *addSerialBtn = new QPushButton(QStringLiteral("＋ 串口通道"));
    addSerialBtn->setObjectName("addCustomSerialBtn");
    auto *addTcpCliBtn = new QPushButton(QStringLiteral("＋ TCP 客户端"));
    addTcpCliBtn->setObjectName("addCustomTcpClientBtn");
    auto *addTcpSrvBtn = new QPushButton(QStringLiteral("＋ TCP 服务端"));
    addTcpSrvBtn->setObjectName("addCustomTcpServerBtn");
    auto *addUdpBtn = new QPushButton(QStringLiteral("＋ UDP 通道"));
    addUdpBtn->setObjectName("addCustomUdpBtn");
    for (auto *b : {addSerialBtn, addTcpCliBtn, addTcpSrvBtn, addUdpBtn}) {
        b->setCursor(Qt::PointingHandCursor);
        addBar->addWidget(b);
    }
    addBar->addStretch();
    chLayout->addLayout(addBar);

    auto *chScroll = new QScrollArea;
    chScroll->setWidgetResizable(true);
    auto *chListContainer = new QWidget;
    auto *chListLayout = new QVBoxLayout(chListContainer);
    chListLayout->setContentsMargins(0, 2, 4, 2);
    chListLayout->setSpacing(8);
    chListLayout->addStretch();
    chScroll->setWidget(chListContainer);
    chLayout->addWidget(chScroll, 1);

    struct ChannelRowWidgets {
        QWidget *card = nullptr;
        TransportKind kind = TransportKind::Serial;
        QLineEdit *nameEdit = nullptr;
        QCheckBox *openTabCheck = nullptr;
        QPushButton *removeBtn = nullptr;
        // Serial controls
        QComboBox *portCombo = nullptr;
        QComboBox *baudCombo = nullptr;
        QComboBox *framingCombo = nullptr;
        // Network controls
        QLineEdit *hostEdit = nullptr;
        QSpinBox *portSpin = nullptr;
        QSpinBox *localPortSpin = nullptr;
        // Send defaults
        QComboBox *formatCombo = nullptr;
        QComboBox *eolCombo = nullptr;
        QComboBox *crcCombo = nullptr;
    };
    auto channelRows = std::make_shared<QVector<ChannelRowWidgets>>();

    auto syncRemoveButtons = [channelRows] {
        const bool canRemove = channelRows->size() > 1;
        for (const auto &r : *channelRows)
            if (r.removeBtn) r.removeBtn->setEnabled(canRemove);
    };

    auto addChannelCard = [&, chListContainer, chListLayout, channelRows, syncRemoveButtons](TransportKind kind) {
        if (channelRows->size() >= 8) return;
        ChannelRowWidgets rw;
        rw.kind = kind;
        rw.card = new QWidget(chListContainer);
        rw.card->setProperty("channelRow", true);
        auto *cardCol = new QVBoxLayout(rw.card);
        cardCol->setContentsMargins(10, 8, 10, 8);
        cardCol->setSpacing(6);

        const int seq = channelRows->size() + 1;
        const QString badgeText = kind == TransportKind::Serial ? QStringLiteral("UART 串口")
                                : kind == TransportKind::TcpClient ? QStringLiteral("TCP Client")
                                : kind == TransportKind::TcpServer ? QStringLiteral("TCP Server")
                                                                   : QStringLiteral("UDP 通道");
        const QString defaultName = kind == TransportKind::Serial ? QStringLiteral("主调试串口 %1").arg(seq)
                                  : kind == TransportKind::TcpClient ? QStringLiteral("设备 TCP 连接 %1").arg(seq)
                                  : kind == TransportKind::TcpServer ? QStringLiteral("本地监听服务 %1").arg(seq)
                                                                     : QStringLiteral("UDP 通信通道 %1").arg(seq);

        auto *r1 = new QHBoxLayout;
        r1->setSpacing(6);
        auto *badge = new QLabel(badgeText);
        badge->setProperty("muted", true);
        rw.nameEdit = new QLineEdit(defaultName);
        rw.nameEdit->setPlaceholderText(QStringLiteral("通道名称"));
        rw.openTabCheck = new QCheckBox(QStringLiteral("展开标签页"));
        rw.openTabCheck->setChecked(true);
        rw.openTabCheck->setToolTip(QStringLiteral("进入工程时自动在工作台顶部开启此通道的独立会话标签页"));
        rw.removeBtn = new QPushButton(QStringLiteral("移除"));
        rw.removeBtn->setProperty("quiet", true);
        r1->addWidget(badge);
        r1->addWidget(rw.nameEdit, 1);
        r1->addWidget(rw.openTabCheck);
        r1->addWidget(rw.removeBtn);
        cardCol->addLayout(r1);

        auto *r2 = new QHBoxLayout;
        r2->setSpacing(6);
        if (kind == TransportKind::Serial) {
            rw.portCombo = new QComboBox;
            rw.portCombo->setEditable(true);
            rw.portCombo->setMinimumWidth(96);
            populateSerialPortCombo(rw.portCombo, seq > 1 ? QStringLiteral("COM%1").arg(seq + 2) : QString());
            rw.baudCombo = new QComboBox;
            for (int b : {9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600})
                rw.baudCombo->addItem(QString::number(b), b);
            rw.baudCombo->setCurrentIndex(rw.baudCombo->findData(115200));
            rw.framingCombo = new QComboBox;
            rw.framingCombo->addItem(QStringLiteral("超时合包 20ms"), QStringLiteral("timeout"));
            rw.framingCombo->addItem(QStringLiteral("CRLF (0D 0A) 断帧"), QStringLiteral("crlf"));
            rw.framingCombo->addItem(QStringLiteral("LF (0A) 断帧"), QStringLiteral("lf"));
            rw.framingCombo->addItem(QStringLiteral("无分帧"), QStringLiteral("none"));
            r2->addWidget(new QLabel(QStringLiteral("端口")));
            r2->addWidget(rw.portCombo, 1);
            r2->addWidget(new QLabel(QStringLiteral("波特率")));
            r2->addWidget(rw.baudCombo);
            r2->addWidget(rw.framingCombo);
        } else if (kind == TransportKind::TcpClient) {
            rw.hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"));
            rw.portSpin = new QSpinBox;
            rw.portSpin->setRange(1, 65535);
            rw.portSpin->setValue(8080);
            rw.framingCombo = new QComboBox;
            rw.framingCombo->addItem(QStringLiteral("无分帧"), QStringLiteral("none"));
            rw.framingCombo->addItem(QStringLiteral("超时合包 20ms"), QStringLiteral("timeout"));
            rw.framingCombo->addItem(QStringLiteral("CRLF 断帧"), QStringLiteral("crlf"));
            r2->addWidget(new QLabel(QStringLiteral("目标地址")));
            r2->addWidget(rw.hostEdit, 1);
            r2->addWidget(new QLabel(QStringLiteral("端口")));
            r2->addWidget(rw.portSpin);
            r2->addWidget(rw.framingCombo);
        } else if (kind == TransportKind::TcpServer) {
            rw.hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"));
            rw.localPortSpin = new QSpinBox;
            rw.localPortSpin->setRange(1, 65535);
            rw.localPortSpin->setValue(9000);
            r2->addWidget(new QLabel(QStringLiteral("监听地址")));
            r2->addWidget(rw.hostEdit, 1);
            r2->addWidget(new QLabel(QStringLiteral("监听端口")));
            r2->addWidget(rw.localPortSpin);
        } else {
            rw.localPortSpin = new QSpinBox;
            rw.localPortSpin->setRange(0, 65535);
            rw.localPortSpin->setSpecialValueText(QStringLiteral("自动分配"));
            rw.localPortSpin->setValue(0);
            rw.hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"));
            rw.portSpin = new QSpinBox;
            rw.portSpin->setRange(1, 65535);
            rw.portSpin->setValue(9000);
            r2->addWidget(new QLabel(QStringLiteral("本地端口")));
            r2->addWidget(rw.localPortSpin);
            r2->addWidget(new QLabel(QStringLiteral("目标")));
            r2->addWidget(rw.hostEdit, 1);
            r2->addWidget(rw.portSpin);
        }
        cardCol->addLayout(r2);

        auto *r3 = new QHBoxLayout;
        r3->setSpacing(6);
        rw.formatCombo = new QComboBox;
        rw.formatCombo->addItem(QStringLiteral("发送: UTF-8 文本"), QStringLiteral("UTF-8"));
        rw.formatCombo->addItem(QStringLiteral("发送: HEX 十六进制"), QStringLiteral("HEX"));
        rw.formatCombo->addItem(QStringLiteral("发送: GBK 中文"), QStringLiteral("GBK"));
        rw.formatCombo->addItem(QStringLiteral("发送: ASCII"), QStringLiteral("ASCII"));
        rw.eolCombo = new QComboBox;
        rw.eolCombo->addItem(QStringLiteral("换行: CRLF"), QStringLiteral("CRLF"));
        rw.eolCombo->addItem(QStringLiteral("换行: LF"), QStringLiteral("LF"));
        rw.eolCombo->addItem(QStringLiteral("换行: 无"), QStringLiteral("none"));
        rw.crcCombo = new QComboBox;
        rw.crcCombo->addItem(QStringLiteral("校验: 无"), QStringLiteral("none"));
        rw.crcCombo->addItem(QStringLiteral("Modbus CRC16"), QStringLiteral("ModbusCRC16"));
        rw.crcCombo->addItem(QStringLiteral("CRC16-CCITT"), QStringLiteral("CRC16CCITT"));
        rw.crcCombo->addItem(QStringLiteral("CRC32"), QStringLiteral("CRC32"));
        rw.crcCombo->addItem(QStringLiteral("XOR 异或"), QStringLiteral("XOR"));
        rw.crcCombo->addItem(QStringLiteral("Sum8 累加和"), QStringLiteral("Sum8"));
        QObject::connect(rw.formatCombo, &QComboBox::currentIndexChanged, rw.card, [eol = rw.eolCombo, fmt = rw.formatCombo] {
            if (fmt->currentData().toString() == QStringLiteral("HEX"))
                eol->setCurrentIndex(eol->findData(QStringLiteral("none")));
        });
        r3->addWidget(rw.formatCombo, 1);
        r3->addWidget(rw.eolCombo);
        r3->addWidget(rw.crcCombo);
        cardCol->addLayout(r3);

        chListLayout->insertWidget(chListLayout->count() - 1, rw.card);
        channelRows->push_back(rw);
        syncRemoveButtons();

        QObject::connect(rw.removeBtn, &QPushButton::clicked, rw.card, [cardPtr = rw.card, channelRows, syncRemoveButtons] {
            if (channelRows->size() <= 1) return;
            for (int i = 0; i < channelRows->size(); ++i) {
                if ((*channelRows)[i].card == cardPtr) {
                    channelRows->removeAt(i);
                    cardPtr->deleteLater();
                    break;
                }
            }
            syncRemoveButtons();
        });
    };

    // Start with 1 ready-to-edit Serial channel by default
    addChannelCard(TransportKind::Serial);

    QObject::connect(addSerialBtn, &QPushButton::clicked, &dialog, [&] { addChannelCard(TransportKind::Serial); });
    QObject::connect(addTcpCliBtn, &QPushButton::clicked, &dialog, [&] { addChannelCard(TransportKind::TcpClient); });
    QObject::connect(addTcpSrvBtn, &QPushButton::clicked, &dialog, [&] { addChannelCard(TransportKind::TcpServer); });
    QObject::connect(addUdpBtn, &QPushButton::clicked, &dialog, [&] { addChannelCard(TransportKind::Udp); });
    QObject::connect(refreshPortsBtn, &QPushButton::clicked, &dialog, [channelRows] {
        for (auto &r : *channelRows)
            if (r.portCombo) populateSerialPortCombo(r.portCombo);
    });

    // Right (42%): Workbench Display Defaults + Initial Workflow Multi-Select
    auto *wfBox = new QFrame;
    wfBox->setProperty("cardBox", true);
    auto *wfCol = new QVBoxLayout(wfBox);
    wfCol->setContentsMargins(12, 10, 12, 10);
    wfCol->setSpacing(8);

    auto *rxTitle = new QLabel(QStringLiteral("2. 工作台默认接收视图"));
    rxTitle->setProperty("sectionTitle", true);
    wfCol->addWidget(rxTitle);

    auto *rxRow = new QHBoxLayout;
    rxRow->setSpacing(6);
    auto *rxViewCombo = new QComboBox;
    rxViewCombo->setObjectName("customReceiveViewMode");
    rxViewCombo->addItem(QStringLiteral("HEX 字节列表"), false);
    rxViewCombo->addItem(QStringLiteral("解码文本视图"), true);
    auto *rxEncCombo = new QComboBox;
    rxEncCombo->setObjectName("customReceiveEncoding");
    rxEncCombo->addItems({QStringLiteral("UTF-8"), QStringLiteral("GBK"), QStringLiteral("Latin-1")});
    auto *pureStreamCheck = new QCheckBox(QStringLiteral("纯净终端"));
    pureStreamCheck->setObjectName("customPureStream");
    pureStreamCheck->setToolTip(QStringLiteral("连续拼接串口/终端文本输出，不插入块头"));
    rxRow->addWidget(rxViewCombo, 1);
    rxRow->addWidget(rxEncCombo);
    rxRow->addWidget(pureStreamCheck);
    wfCol->addLayout(rxRow);

    auto *wfHead = new QHBoxLayout;
    auto *wfTitle = new QLabel(QStringLiteral("3. 勾选初始测试工作流（可多选或全不选）"));
    wfTitle->setProperty("sectionTitle", true);
    auto *clearWfBtn = new QPushButton(QStringLiteral("清空勾选"));
    clearWfBtn->setProperty("quiet", true);
    wfHead->addWidget(wfTitle, 1);
    wfHead->addWidget(clearWfBtn);
    wfCol->addLayout(wfHead);

    auto *wfCheckList = new QListWidget;
    wfCheckList->setObjectName("newProjectWorkflowChecklist");
    wfCheckList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    wfCheckList->setTextElideMode(Qt::ElideRight);
    for (const auto &tpl : workflowTemplates()) {
        auto *item = new QListWidgetItem(QStringLiteral("[%1] %2").arg(tpl.category, tpl.title), wfCheckList);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(tpl.key == QStringLiteral("blank") ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, tpl.key);
        item->setToolTip(tpl.summary);
    }
    wfCol->addWidget(wfCheckList, 1);
    QObject::connect(clearWfBtn, &QPushButton::clicked, &dialog, [wfCheckList] {
        for (int i = 0; i < wfCheckList->count(); ++i)
            wfCheckList->item(i)->setCheckState(Qt::Unchecked);
    });

    customRow->addWidget(chBox, 14);
    customRow->addWidget(wfBox, 10);
    modeStack->addWidget(customPage);

    // =========================================================================
    // PAGE 1: Context-Aware Industry Blueprints
    // =========================================================================
    auto *bpPage = new QWidget;
    auto *bpRow = new QHBoxLayout(bpPage);
    bpRow->setContentsMargins(0, 0, 0, 0);
    bpRow->setSpacing(12);

    auto *bpLeftBox = new QFrame;
    bpLeftBox->setProperty("cardBox", true);
    auto *bpLeftCol = new QVBoxLayout(bpLeftBox);
    bpLeftCol->setContentsMargins(12, 10, 12, 10);
    bpLeftCol->setSpacing(6);
    auto *bpListLabel = new QLabel(QStringLiteral("1. 选择行业场景预设"));
    bpListLabel->setProperty("sectionTitle", true);
    bpLeftCol->addWidget(bpListLabel);

    auto *bpList = new QListWidget;
    bpList->setObjectName("newProjectBlueprintList");
    bpList->setMinimumWidth(290);
    bpList->setWordWrap(true);
    bpList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    const auto blueprints = workspaceProjectBlueprints();
    for (const auto &bp : blueprints) {
        auto *item = new QListWidgetItem(QStringLiteral("[%1]  %2\n%3").arg(bp.category, bp.title, bp.summary), bpList);
        item->setData(Qt::UserRole, bp.key);
        item->setToolTip(bp.summary);
    }
    bpLeftCol->addWidget(bpList, 1);
    bpRow->addWidget(bpLeftBox, 11);

    auto *bpRightBox = new QFrame;
    bpRightBox->setProperty("cardBox", true);
    auto *bpRightCol = new QVBoxLayout(bpRightBox);
    bpRightCol->setContentsMargins(14, 10, 14, 10);
    bpRightCol->setSpacing(7);

    auto *bpRightTitle = new QLabel(QStringLiteral("2. 预设资产清单与目标硬件参数"));
    bpRightTitle->setProperty("sectionTitle", true);
    bpRightCol->addWidget(bpRightTitle);

    auto *bpSummary = new QLabel;
    bpSummary->setObjectName("newProjectBlueprintSummary");
    bpSummary->setWordWrap(true);
    bpSummary->setProperty("muted", true);
    bpRightCol->addWidget(bpSummary);

    auto *hwForm = new QFormLayout;
    hwForm->setSpacing(6);
    auto *serialRowWidget = new QWidget;
    serialRowWidget->setMinimumHeight(32);
    auto *serialRowLayout = new QHBoxLayout(serialRowWidget);
    serialRowLayout->setContentsMargins(0, 0, 0, 0);
    serialRowLayout->setSpacing(6);
    auto *serialCombo = new QComboBox;
    serialCombo->setObjectName("newProjectSerialPort");
    serialCombo->setEditable(true);
    populateSerialPortCombo(serialCombo);
    auto *bpRefreshSerialBtn = new QPushButton(QStringLiteral("刷新"));
    bpRefreshSerialBtn->setProperty("quiet", true);
    serialRowLayout->addWidget(serialCombo, 1);
    serialRowLayout->addWidget(bpRefreshSerialBtn);
    QObject::connect(bpRefreshSerialBtn, &QPushButton::clicked, &dialog, [serialCombo] { populateSerialPortCombo(serialCombo); });

    auto *baudCombo = new QComboBox;
    baudCombo->setObjectName("newProjectBaudRate");
    for (int b : {9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600})
        baudCombo->addItem(QString::number(b), b);

    auto *hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"));
    hostEdit->setObjectName("newProjectRemoteHost");
    auto *portSpin = new QSpinBox;
    portSpin->setObjectName("newProjectRemotePort");
    portSpin->setRange(1, 65535);
    portSpin->setValue(502);
    auto *slaveSpin = new QSpinBox;
    slaveSpin->setObjectName("newProjectSlaveId");
    slaveSpin->setRange(1, 247);
    slaveSpin->setValue(1);

    hwForm->addRow(QStringLiteral("目标串口设备"), serialRowWidget);
    hwForm->addRow(QStringLiteral("串口波特率"), baudCombo);
    hwForm->addRow(QStringLiteral("目标地址 / IP"), hostEdit);
    hwForm->addRow(QStringLiteral("目标网络端口"), portSpin);
    hwForm->addRow(QStringLiteral("Modbus 从站号"), slaveSpin);
    bpRightCol->addLayout(hwForm);

    auto *assetOptsBox = new QVBoxLayout;
    assetOptsBox->setSpacing(5);
    auto *optTitle = new QLabel(QStringLiteral("3. 选择随工程预置的配套资产"));
    optTitle->setProperty("sectionTitle", true);
    auto *incCommandsCheck = new QCheckBox(QStringLiteral("预置场景常用快捷指令集"));
    incCommandsCheck->setObjectName("bpIncludeCommands");
    incCommandsCheck->setChecked(true);
    auto *incAutoReplyCheck = new QCheckBox(QStringLiteral("预置本地模拟应答规则（便于无硬件闭环自测）"));
    incAutoReplyCheck->setObjectName("bpIncludeAutoReply");
    incAutoReplyCheck->setChecked(true);
    auto *incWorkflowsCheck = new QCheckBox(QStringLiteral("预置配套自动化测试工作流脚本"));
    incWorkflowsCheck->setObjectName("bpIncludeWorkflows");
    incWorkflowsCheck->setChecked(true);
    assetOptsBox->addWidget(optTitle);
    assetOptsBox->addWidget(incCommandsCheck);
    assetOptsBox->addWidget(incAutoReplyCheck);
    assetOptsBox->addWidget(incWorkflowsCheck);
    bpRightCol->addLayout(assetOptsBox);
    bpRightCol->addStretch();

    bpRow->addWidget(bpRightBox, 13);
    modeStack->addWidget(bpPage);

    auto applyBlueprintDefaults = [&](int row) {
        if (row < 0 || row >= blueprints.size()) return;
        const auto &bp = blueprints[row];
        QString details = bp.summary + QStringLiteral("\n");
        for (const auto &line : bp.assetHighlights)
            details += QStringLiteral("\n• ") + line;
        bpSummary->setText(details);

        hwForm->setRowVisible(serialRowWidget, bp.usesSerial);
        hwForm->setRowVisible(baudCombo, bp.usesSerial);
        hwForm->setRowVisible(hostEdit, bp.usesNetwork);
        hwForm->setRowVisible(portSpin, bp.usesNetwork);
        hwForm->setRowVisible(slaveSpin, bp.usesSlaveId);

        const int bIdx = baudCombo->findData(bp.defaultBaudRate);
        if (bIdx >= 0) baudCombo->setCurrentIndex(bIdx);
        hostEdit->setText(bp.defaultRemoteHost);
        portSpin->setValue(bp.defaultRemotePort);
        slaveSpin->setValue(bp.defaultSlaveId);
        const bool isBlank = (bp.key == QStringLiteral("blank"));
        incCommandsCheck->setVisible(!isBlank);
        incAutoReplyCheck->setVisible(!isBlank);
        incWorkflowsCheck->setVisible(!isBlank);

        if (!userEditedName && modeStack->currentIndex() == 1) {
            nameEdit->setText(suggestUniqueName(bp.title));
        }
    };
    QObject::connect(bpList, &QListWidget::currentRowChanged, &dialog, applyBlueprintDefaults);
    bpList->setCurrentRow(0);

    // =========================================================================
    // PAGE 2: Save Current Live Workbench State as New Project
    // =========================================================================
    auto *snapPage = new QFrame;
    snapPage->setProperty("cardBox", true);
    auto *snapLayout = new QVBoxLayout(snapPage);
    snapLayout->setContentsMargins(18, 14, 18, 14);
    snapLayout->setSpacing(10);

    auto *snapTitle = new QLabel(QStringLiteral("将当前调试工作台现场直接沉淀为独立工程"));
    snapTitle->setProperty("sectionTitle", true);
    snapLayout->addWidget(snapTitle);

    LiveWorkspaceStateInput capturedLive;
    if (liveStateProvider) {
        capturedLive = liveStateProvider();
    } else {
        QString ignore;
        capturedLive.profiles = loadProfiles(&ignore);
        capturedLive.commands = loadCommands(&ignore);
        capturedLive.autoReplyRules = loadAutoReplyRules(&ignore);
        capturedLive.workbench = loadProjectWorkbenchState();
        capturedLive.projectVariables = activeWorkspaceProject().projectVariables;
    }

    QStringList profNames;
    for (int i = 0; i < std::min<int>(capturedLive.profiles.size(), 5); ++i)
        profNames << QString::fromUtf8(capturedLive.profiles[i].name.c_str());

    auto *snapInfo = new QLabel(QStringLiteral(
        "适合你已经在当前工作台配好了串口/网口参数、多会话标签、编码/CRC 与常用指令，希望一键归档为专属项目以便日后随时切回：\n\n"
        "• 当前连接方案：%1 个（%2）\n"
        "• 当前并发会话标签：%3 个（完整保留各标签页的发送内容、HEX/GBK 编码、换行与 CRC 校验配置）\n"
        "• 当前快捷指令库：%4 条\n"
        "• 当前自动应答规则：%5 条\n"
        "• 当前工作流脚本：%6 条")
            .arg(capturedLive.profiles.size())
            .arg(profNames.isEmpty() ? QStringLiteral("默认方案") : profNames.join(QStringLiteral("、")))
            .arg(std::max<int>(1, capturedLive.workbench.tabs.size()))
            .arg(capturedLive.commands.size())
            .arg(capturedLive.autoReplyRules.size())
            .arg(capturedLive.workflows.size()));
    snapInfo->setWordWrap(true);
    snapInfo->setProperty("muted", true);
    snapLayout->addWidget(snapInfo);

    auto *snapCmdsCheck = new QCheckBox(QStringLiteral("包含当前快捷指令库 (%1 条)").arg(capturedLive.commands.size()));
    snapCmdsCheck->setObjectName("snapIncludeCommands");
    snapCmdsCheck->setChecked(true);
    auto *snapRulesCheck = new QCheckBox(QStringLiteral("包含当前自动应答规则 (%1 条)").arg(capturedLive.autoReplyRules.size()));
    snapRulesCheck->setObjectName("snapIncludeAutoReply");
    snapRulesCheck->setChecked(true);
    auto *snapFlowsCheck = new QCheckBox(QStringLiteral("包含当前工程/画布工作流 (%1 条)").arg(capturedLive.workflows.size()));
    snapFlowsCheck->setObjectName("snapIncludeWorkflows");
    snapFlowsCheck->setChecked(true);
    snapLayout->addWidget(snapCmdsCheck);
    snapLayout->addWidget(snapRulesCheck);
    snapLayout->addWidget(snapFlowsCheck);
    snapLayout->addStretch();
    modeStack->addWidget(snapPage);

    root->addWidget(modeStack, 1);

    auto selectMode = [&](int idx) {
        const int clamped = std::clamp(idx, 0, 2);
        modeStack->setCurrentIndex(clamped);
        for (int i = 0; i < 3; ++i)
            modeCards[std::size_t(i)]->setChecked(i == clamped);
        if (!userEditedName) {
            if (clamped == 0)
                nameEdit->setText(suggestUniqueName(QStringLiteral("新设备联调工程")));
            else if (clamped == 1 && bpList->currentRow() >= 0 && bpList->currentRow() < blueprints.size())
                nameEdit->setText(suggestUniqueName(blueprints[bpList->currentRow()].title));
            else if (clamped == 2)
                nameEdit->setText(suggestUniqueName(activeWorkspaceProject().name + QStringLiteral(" 现场归档")));
        }
    };
    for (int i = 0; i < 3; ++i) {
        QObject::connect(modeCards[std::size_t(i)], &QPushButton::clicked, &dialog, [&, i] { selectMode(i); });
    }
    selectMode(initialMode);

    // 5. Error Banner & Footer
    auto *errLabel = new QLabel;
    errLabel->setObjectName("newProjectErrorLabel");
    errLabel->setProperty("error", true);
    errLabel->setWordWrap(true);
    errLabel->hide();
    root->addWidget(errLabel);

    auto *footer = new QHBoxLayout;
    footer->setSpacing(10);
    auto *importBtn = new QPushButton(QStringLiteral("导入已有工程包 (.pbproj.json)…"));
    importBtn->setObjectName("newProjectImportBundleBtn");
    importBtn->setProperty("quiet", true);
    footer->addWidget(importBtn);
    footer->addStretch();

    auto *cancelBtn = new QPushButton(QStringLiteral("取消"));
    cancelBtn->setObjectName("newProjectCancelBtn");
    auto *createBtn = new QPushButton(QStringLiteral("创建并进入工程"));
    createBtn->setObjectName("newProjectCreateBtn");
    createBtn->setProperty("primary", true);
    createBtn->setDefault(true);
    footer->addWidget(cancelBtn);
    footer->addWidget(createBtn);
    root->addLayout(footer);

    std::optional<WorkspaceProjectInfo> created;
    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);

    QObject::connect(importBtn, &QPushButton::clicked, &dialog, [&] {
        const QString file = QFileDialog::getOpenFileName(
            &dialog, QStringLiteral("导入 PortBridge 联调工程包"), {},
            QStringLiteral("PortBridge 联调工程包 (*.pbproj.json);;JSON (*.json)"));
        if (file.isEmpty()) return;
        WorkspaceProjectInfo imported;
        QString why;
        if (!importWorkspaceProjectBundle(file, &imported, &why)) {
            errLabel->setText(why);
            errLabel->show();
            return;
        }
        created = imported;
        dialog.accept();
    });

    QObject::connect(createBtn, &QPushButton::clicked, &dialog, [&] {
        const QString trimmedName = nameEdit->text().trimmed();
        if (trimmedName.isEmpty()) {
            errLabel->setText(QStringLiteral("请填写工程名称。"));
            errLabel->show();
            nameEdit->setFocus();
            return;
        }
        for (const auto &existing : existingProjects) {
            if (existing.name.compare(trimmedName, Qt::CaseInsensitive) == 0) {
                errLabel->setText(QStringLiteral("已存在同名工程「%1」，请修改工程名称以区分不同项目。").arg(trimmedName));
                errLabel->show();
                nameEdit->setFocus();
                nameEdit->selectAll();
                return;
            }
        }

        WorkspaceProjectInfo info;
        QString why;
        const int mode = modeStack->currentIndex();

        if (mode == 0) {
            CustomProjectSpec spec;
            spec.name = trimmedName;
            spec.description = descEdit->text().trimmed();
            spec.defaultTextDisplay = rxViewCombo->currentData().toBool();
            spec.receiveEncoding = rxEncCombo->currentText();
            spec.pureStream = pureStreamCheck->isChecked();

            for (const auto &rw : *channelRows) {
                CustomChannelSpec ch;
                ch.name = rw.nameEdit ? rw.nameEdit->text().trimmed() : QString();
                ch.kind = rw.kind;
                ch.openAsTab = !rw.openTabCheck || rw.openTabCheck->isChecked();
                if (rw.kind == TransportKind::Serial) {
                    ch.serialPort = rw.portCombo ? rw.portCombo->currentText().trimmed() : QStringLiteral("COM3");
                    ch.baudRate = rw.baudCombo ? rw.baudCombo->currentData().toInt() : 115200;
                } else if (rw.kind == TransportKind::TcpClient) {
                    ch.localAddress = QStringLiteral("0.0.0.0");
                    ch.localPort = 0;
                    ch.remoteHost = rw.hostEdit ? rw.hostEdit->text().trimmed() : QStringLiteral("127.0.0.1");
                    ch.remotePort = rw.portSpin ? rw.portSpin->value() : 8080;
                } else if (rw.kind == TransportKind::TcpServer) {
                    ch.localAddress = rw.hostEdit ? rw.hostEdit->text().trimmed() : QStringLiteral("127.0.0.1");
                    ch.localPort = rw.localPortSpin ? rw.localPortSpin->value() : 9000;
                    ch.remoteHost = QStringLiteral("127.0.0.1");
                    ch.remotePort = 9000;
                } else {
                    ch.localAddress = QStringLiteral("127.0.0.1");
                    ch.localPort = rw.localPortSpin ? rw.localPortSpin->value() : 0;
                    ch.remoteHost = rw.hostEdit ? rw.hostEdit->text().trimmed() : QStringLiteral("127.0.0.1");
                    ch.remotePort = rw.portSpin ? rw.portSpin->value() : 9000;
                }
                if (rw.framingCombo) {
                    const QString fk = rw.framingCombo->currentData().toString();
                    if (fk == QStringLiteral("timeout")) {
                        ch.framingMode = QStringLiteral("timeout");
                        ch.framingTimeoutMs = 20;
                    } else if (fk == QStringLiteral("crlf")) {
                        ch.framingMode = QStringLiteral("delimiter");
                        ch.framingDelimiter = QStringLiteral("0D 0A");
                    } else if (fk == QStringLiteral("lf")) {
                        ch.framingMode = QStringLiteral("delimiter");
                        ch.framingDelimiter = QStringLiteral("0A");
                    } else {
                        ch.framingMode = QStringLiteral("none");
                    }
                }
                const QString fmt = rw.formatCombo ? rw.formatCombo->currentData().toString() : QStringLiteral("UTF-8");
                ch.sendHex = (fmt == QStringLiteral("HEX"));
                ch.encoding = ch.sendHex ? QStringLiteral("UTF-8") : fmt;
                ch.eol = rw.eolCombo ? rw.eolCombo->currentData().toString() : QStringLiteral("none");
                ch.checksum = rw.crcCombo ? rw.crcCombo->currentData().toString() : QStringLiteral("none");
                spec.channels.push_back(ch);
            }

            for (int i = 0; i < wfCheckList->count(); ++i) {
                if (wfCheckList->item(i)->checkState() == Qt::Checked)
                    spec.workflowTemplateKeys.append(wfCheckList->item(i)->data(Qt::UserRole).toString());
            }

            if (!createCustomWorkspaceProject(spec, &info, &why)) {
                errLabel->setText(why);
                errLabel->show();
                if (errorOut) *errorOut = why;
                return;
            }
        } else if (mode == 1) {
            const int row = std::max(0, bpList->currentRow());
            const QString bpKey = row < blueprints.size() ? blueprints[row].key : QStringLiteral("blank");
            ProjectBlueprintParams params;
            params.serialPort = serialCombo->currentText().trimmed();
            params.baudRate = baudCombo->currentData().toInt();
            params.remoteHost = hostEdit->text().trimmed();
            params.remotePort = portSpin->value();
            params.slaveId = slaveSpin->value();
            params.includeSampleCommands = incCommandsCheck->isChecked();
            params.includeAutoReplyRules = incAutoReplyCheck->isChecked();
            params.includeSampleWorkflows = incWorkflowsCheck->isChecked();

            if (!createWorkspaceProject(trimmedName, descEdit->text(), bpKey, params, &info, &why)) {
                errLabel->setText(why);
                errLabel->show();
                if (errorOut) *errorOut = why;
                return;
            }
        } else {
            LiveWorkspaceStateInput filtered = capturedLive;
            if (!snapCmdsCheck->isChecked()) filtered.commands.clear();
            if (!snapRulesCheck->isChecked()) filtered.autoReplyRules.clear();
            if (!snapFlowsCheck->isChecked()) filtered.workflows.clear();

            if (!createWorkspaceProjectFromLiveState(trimmedName, descEdit->text(), filtered, &info, &why)) {
                errLabel->setText(why);
                errLabel->show();
                if (errorOut) *errorOut = why;
                return;
            }
        }

        created = info;
        dialog.accept();
    });

    if (dialog.exec() == QDialog::Accepted)
        return created;
    return std::nullopt;
}

inline bool showEditProjectMetaDialog(QWidget *parent, WorkspaceProjectInfo *projectInOut) {
    if (!projectInOut) return false;
    const bool dark = parent ? parent->window()->property("darkTheme").toBool() : true;
    QDialog dialog(parent);
    dialog.setObjectName("editWorkspaceProjectDialog");
    dialog.setProperty("darkTheme", dark);
    dialog.setFont(design::font(13));
    dialog.setPalette(design::textPalette(dialog.palette(), dark));
    design::soft::enable(&dialog, dark);
    dialog.setStyleSheet(dialogStyleSheet(dark));
    dialog.setWindowTitle(QStringLiteral("工程设置与公共变量 — %1").arg(projectInOut->name));
    dialog.resize(650, 500);

    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(10);

    auto *form = new QFormLayout;
    form->setSpacing(8);
    auto *nameEdit = new QLineEdit(projectInOut->name);
    nameEdit->setObjectName("editProjectName");
    nameEdit->setEnabled(projectInOut->id != QStringLiteral("default"));
    auto *descEdit = new QLineEdit(projectInOut->description);
    descEdit->setObjectName("editProjectDescription");
    auto *dirLabel = new QLabel(workspaceProjectDirectory(projectInOut->id));
    dirLabel->setProperty("muted", true);
    dirLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(QStringLiteral("工程名称"), nameEdit);
    form->addRow(QStringLiteral("项目备注"), descEdit);
    form->addRow(QStringLiteral("存储目录"), dirLabel);
    root->addLayout(form);

    auto *varHeader = new QHBoxLayout;
    varHeader->addWidget(new QLabel(QStringLiteral("工程公共环境变量（本工程内所有工作流可直接通过 ${变量名} 引用）：")), 1);
    auto *addBtn = new QPushButton(QStringLiteral("＋ 新增变量"));
    auto *delBtn = new QPushButton(QStringLiteral("删除选中"));
    varHeader->addWidget(addBtn);
    varHeader->addWidget(delBtn);
    root->addLayout(varHeader);

    auto *table = new QTableWidget(0, 3);
    table->setObjectName("editProjectVariablesTable");
    table->setHorizontalHeaderLabels({QStringLiteral("变量名"), QStringLiteral("类型 (string/number/bool)"), QStringLiteral("值")});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->setColumnWidth(0, 165);
    table->setColumnWidth(1, 175);
    for (auto it = projectInOut->projectVariables.constBegin(); it != projectInOut->projectVariables.constEnd(); ++it) {
        const int r = table->rowCount();
        table->insertRow(r);
        const auto v = it.value();
        const QString t = v.isDouble() ? QStringLiteral("number") : v.isBool() ? QStringLiteral("bool") : QStringLiteral("string");
        const QString s = v.isDouble() ? QString::number(v.toDouble(), 'g', 15) : v.isBool() ? (v.toBool() ? QStringLiteral("true") : QStringLiteral("false")) : v.toString();
        table->setItem(r, 0, new QTableWidgetItem(it.key()));
        table->setItem(r, 1, new QTableWidgetItem(t));
        table->setItem(r, 2, new QTableWidgetItem(s));
    }
    root->addWidget(table, 1);

    QObject::connect(addBtn, &QPushButton::clicked, &dialog, [table] {
        const int r = table->rowCount();
        table->insertRow(r);
        table->setItem(r, 0, new QTableWidgetItem(QStringLiteral("envVar%1").arg(r + 1)));
        table->setItem(r, 1, new QTableWidgetItem(QStringLiteral("string")));
        table->setItem(r, 2, new QTableWidgetItem(QStringLiteral("")));
    });
    QObject::connect(delBtn, &QPushButton::clicked, &dialog, [table] {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
    });

    auto *footer = new QHBoxLayout;
    auto *openDirBtn = new QPushButton(QStringLiteral("在资源管理器中打开目录"));
    openDirBtn->setProperty("quiet", true);
    QObject::connect(openDirBtn, &QPushButton::clicked, &dialog, [id = projectInOut->id] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(workspaceProjectDirectory(id)));
    });
    footer->addWidget(openDirBtn);
    footer->addStretch();
    auto *cancelBtn = new QPushButton(QStringLiteral("取消"));
    auto *saveBtn = new QPushButton(QStringLiteral("保存工程设置"));
    saveBtn->setProperty("primary", true);
    footer->addWidget(cancelBtn);
    footer->addWidget(saveBtn);
    root->addLayout(footer);

    QObject::connect(cancelBtn, &QPushButton::clicked, &dialog, &QDialog::reject);
    QObject::connect(saveBtn, &QPushButton::clicked, &dialog, [&] {
        if (projectInOut->id != QStringLiteral("default") && !nameEdit->text().trimmed().isEmpty())
            projectInOut->name = nameEdit->text().trimmed();
        projectInOut->description = descEdit->text().trimmed();
        QJsonObject vars;
        static const QRegularExpression ident(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
        for (int r = 0; r < table->rowCount(); ++r) {
            const QString k = table->item(r, 0) ? table->item(r, 0)->text().trimmed() : QString();
            const QString t = table->item(r, 1) ? table->item(r, 1)->text().trimmed().toLower() : QStringLiteral("string");
            const QString val = table->item(r, 2) ? table->item(r, 2)->text() : QString();
            if (k.isEmpty() || !ident.match(k).hasMatch()) continue;
            if (t == QStringLiteral("number")) {
                bool ok = false;
                const double d = val.toDouble(&ok);
                vars[k] = ok ? d : 0.0;
            } else if (t == QStringLiteral("bool")) {
                vars[k] = (val.trimmed().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0 || val.trimmed() == QStringLiteral("1"));
            } else {
                vars[k] = val;
            }
        }
        projectInOut->projectVariables = vars;
        if (updateWorkspaceProjectMeta(*projectInOut, nullptr))
            dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}

inline void showProjectManagerDialog(
    QWidget *parent,
    std::function<bool(const QString &projectId)> switchProjectCallback,
    std::function<LiveWorkspaceStateInput()> liveStateProvider = {}) {

    const bool dark = parent ? parent->window()->property("darkTheme").toBool() : true;
    QDialog dialog(parent);
    dialog.setObjectName("projectManagerHubDialog");
    dialog.setProperty("darkTheme", dark);
    dialog.setFont(design::font(13));
    dialog.setPalette(design::textPalette(dialog.palette(), dark));
    design::soft::enable(&dialog, dark);
    dialog.setStyleSheet(dialogStyleSheet(dark));
    dialog.setWindowTitle(QStringLiteral("联调工程管理中心"));
    dialog.resize(840, 540);

    auto *root = new QVBoxLayout(&dialog);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    auto *topBar = new QHBoxLayout;
    auto *title = new QLabel(QStringLiteral("联调工程管理中心"));
    title->setProperty("dialogHeading", true);
    topBar->addWidget(title);
    topBar->addStretch();
    auto *searchEdit = new QLineEdit;
    searchEdit->setObjectName("projectHubSearch");
    searchEdit->setPlaceholderText(QStringLiteral("搜索工程名称、端口或备注…"));
    searchEdit->setMinimumWidth(220);
    auto *newBtn = new QPushButton(QStringLiteral("＋ 新建工程…"));
    newBtn->setObjectName("projectHubNewBtn");
    newBtn->setProperty("primary", true);
    auto *importBtn = new QPushButton(QStringLiteral("导入工程包…"));
    importBtn->setObjectName("projectHubImportBtn");
    topBar->addWidget(searchEdit);
    topBar->addWidget(importBtn);
    topBar->addWidget(newBtn);
    root->addLayout(topBar);

    auto *list = new QListWidget;
    list->setObjectName("projectHubList");
    root->addWidget(list, 1);

    auto *actionBar = new QHBoxLayout;
    actionBar->setSpacing(8);
    auto *switchBtn = new QPushButton(QStringLiteral("切换至此工程"));
    switchBtn->setObjectName("projectHubSwitchBtn");
    switchBtn->setProperty("primary", true);
    auto *editMetaBtn = new QPushButton(QStringLiteral("工程设置与变量…"));
    editMetaBtn->setObjectName("projectHubEditMetaBtn");
    auto *cloneBtn = new QPushButton(QStringLiteral("克隆副本"));
    cloneBtn->setObjectName("projectHubCloneBtn");
    auto *exportBtn = new QPushButton(QStringLiteral("导出 .pbproj.json…"));
    exportBtn->setObjectName("projectHubExportBtn");
    auto *openDirBtn = new QPushButton(QStringLiteral("打开目录"));
    openDirBtn->setObjectName("projectHubOpenDirBtn");
    auto *deleteBtn = new QPushButton(QStringLiteral("删除工程"));
    deleteBtn->setObjectName("projectHubDeleteBtn");
    auto *closeBtn = new QPushButton(QStringLiteral("关闭"));

    actionBar->addWidget(switchBtn);
    actionBar->addWidget(editMetaBtn);
    actionBar->addWidget(cloneBtn);
    actionBar->addWidget(exportBtn);
    actionBar->addWidget(openDirBtn);
    actionBar->addWidget(deleteBtn);
    actionBar->addStretch();
    actionBar->addWidget(closeBtn);
    root->addLayout(actionBar);

    auto populateList = [&] {
        const QString q = searchEdit->text().trimmed();
        const QString curId = activeWorkspaceProjectId();
        list->clear();
        for (const auto &p : listWorkspaceProjects()) {
            const auto st = inspectWorkspaceProjectStats(p.id);
            const QString searchBlob = p.name + " " + p.description + " " + st.primarySummary;
            if (!q.isEmpty() && !searchBlob.contains(q, Qt::CaseInsensitive))
                continue;
            const bool isCur = (p.id == curId);
            const QString stamp = p.updatedMs > 0
                ? QDateTime::fromMSecsSinceEpoch(p.updatedMs).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                : QStringLiteral("默认内置");
            const QString badge = isCur ? QStringLiteral("● [当前活动]  ") : QStringLiteral("○ ");
            const QString descPart = p.description.isEmpty() ? QString() : (QStringLiteral(" — ") + p.description);
            const QString endpoints = st.primarySummary.isEmpty() ? QStringLiteral("标准配置") : st.primarySummary;
            const QString text = QStringLiteral("%1%2%3\n   %4  |  %5 个方案 · %6 个标签页 · %7 条指令 · %8 条流程 · %9")
                                     .arg(badge, p.name, descPart, endpoints)
                                     .arg(st.profileCount)
                                     .arg(st.tabCount)
                                     .arg(st.commandCount)
                                     .arg(st.workflowCount)
                                     .arg(stamp);
            auto *item = new QListWidgetItem(text, list);
            item->setData(Qt::UserRole, p.id);
            if (isCur) {
                auto f = item->font();
                f.setBold(true);
                item->setFont(f);
                list->setCurrentItem(item);
            }
        }
        if (!list->currentItem() && list->count() > 0)
            list->setCurrentRow(0);
    };

    auto updateActionButtons = [&] {
        auto *item = list->currentItem();
        const QString selId = item ? item->data(Qt::UserRole).toString() : QString();
        const bool hasSel = !selId.isEmpty();
        const bool isCurrent = (selId == activeWorkspaceProjectId());
        switchBtn->setEnabled(hasSel && !isCurrent);
        editMetaBtn->setEnabled(hasSel);
        cloneBtn->setEnabled(hasSel);
        exportBtn->setEnabled(hasSel);
        openDirBtn->setEnabled(hasSel);
        deleteBtn->setEnabled(hasSel && selId != QStringLiteral("default"));
    };

    QObject::connect(list, &QListWidget::currentRowChanged, &dialog, [&](int) { updateActionButtons(); });
    QObject::connect(searchEdit, &QLineEdit::textChanged, &dialog, [&](const QString &) {
        populateList();
        updateActionButtons();
    });
    QObject::connect(closeBtn, &QPushButton::clicked, &dialog, &QDialog::accept);

    auto switchSelected = [&] {
        auto *item = list->currentItem();
        if (!item) return;
        const QString targetId = item->data(Qt::UserRole).toString();
        if (targetId.isEmpty() || targetId == activeWorkspaceProjectId()) return;
        if (switchProjectCallback && switchProjectCallback(targetId)) {
            dialog.accept();
        }
    };
    QObject::connect(switchBtn, &QPushButton::clicked, &dialog, switchSelected);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dialog, [&](QListWidgetItem *) { switchSelected(); });

    QObject::connect(newBtn, &QPushButton::clicked, &dialog, [&] {
        auto created = showNewProjectWizard(&dialog, nullptr, liveStateProvider, 0);
        if (created && switchProjectCallback) {
            switchProjectCallback(created->id);
            dialog.accept();
        }
    });
    QObject::connect(importBtn, &QPushButton::clicked, &dialog, [&] {
        const QString in = QFileDialog::getOpenFileName(&dialog, QStringLiteral("导入联调工程包"), {},
            QStringLiteral("PortBridge 联调工程包 (*.pbproj.json);;JSON (*.json)"));
        if (in.isEmpty()) return;
        WorkspaceProjectInfo imported;
        QString err;
        if (importWorkspaceProjectBundle(in, &imported, &err) && switchProjectCallback) {
            switchProjectCallback(imported.id);
            dialog.accept();
        }
    });
    QObject::connect(editMetaBtn, &QPushButton::clicked, &dialog, [&] {
        auto *item = list->currentItem();
        if (!item) return;
        const QString selId = item->data(Qt::UserRole).toString();
        for (auto p : listWorkspaceProjects()) {
            if (p.id == selId) {
                if (showEditProjectMetaDialog(&dialog, &p))
                    populateList();
                break;
            }
        }
    });
    QObject::connect(cloneBtn, &QPushButton::clicked, &dialog, [&] {
        auto *item = list->currentItem();
        if (!item) return;
        const QString selId = item->data(Qt::UserRole).toString();
        QString baseName = QStringLiteral("工程副本");
        for (const auto &p : listWorkspaceProjects())
            if (p.id == selId) baseName = p.name + QStringLiteral(" 副本");
        bool ok = false;
        const QString newName = QInputDialog::getText(&dialog, QStringLiteral("克隆工程"),
            QStringLiteral("新工程名称："), QLineEdit::Normal, baseName, &ok);
        if (!ok || newName.trimmed().isEmpty()) return;
        WorkspaceProjectInfo cloned;
        QString err;
        if (cloneWorkspaceProject(selId, newName.trimmed(), &cloned, &err))
            populateList();
    });
    QObject::connect(exportBtn, &QPushButton::clicked, &dialog, [&] {
        auto *item = list->currentItem();
        if (!item) return;
        const QString selId = item->data(Qt::UserRole).toString();
        QString defaultName = QStringLiteral("project.pbproj.json");
        for (const auto &p : listWorkspaceProjects())
            if (p.id == selId) defaultName = p.name + QStringLiteral(".pbproj.json");
        const QString out = QFileDialog::getSaveFileName(&dialog, QStringLiteral("导出联调工程包"),
            defaultName, QStringLiteral("PortBridge 联调工程包 (*.pbproj.json)"));
        if (!out.isEmpty()) {
            QString err;
            exportWorkspaceProjectBundle(selId, out, &err);
        }
    });
    QObject::connect(openDirBtn, &QPushButton::clicked, &dialog, [&] {
        auto *item = list->currentItem();
        if (!item) return;
        QDesktopServices::openUrl(QUrl::fromLocalFile(workspaceProjectDirectory(item->data(Qt::UserRole).toString())));
    });
    QObject::connect(deleteBtn, &QPushButton::clicked, &dialog, [&] {
        auto *item = list->currentItem();
        if (!item) return;
        const QString selId = item->data(Qt::UserRole).toString();
        if (selId == QStringLiteral("default")) return;
        if (selId == activeWorkspaceProjectId() && switchProjectCallback)
            switchProjectCallback(QStringLiteral("default"));
        deleteWorkspaceProject(selId);
        populateList();
        updateActionButtons();
    });

    populateList();
    updateActionButtons();
    dialog.exec();
}

} // namespace portbridge::projectUi
