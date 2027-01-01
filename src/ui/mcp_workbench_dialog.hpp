#pragma once

#include "portbridge/local_mcp_bridge.hpp"
#include "ui/design_widgets.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>

namespace portbridge::ui {

inline void showLocalMcpBridgeDialog(
    QWidget* parent,
    LocalMcpBridge* mcpBridge,
    const QString& projectId,
    int sessionTabCount,
    const std::function<void()>& onStateChanged) {
    if (!mcpBridge) return;
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("localMcpBridgeDialog"));
    dlg.setWindowTitle(QStringLiteral("本地 AI / MCP 桥接（仅限 127.0.0.1 · 工程会话隔离 · 默认只读脱敏）"));
    dlg.resize(600, 490);
    auto* l = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setVerticalSpacing(8);

    auto* enableCheck = new QCheckBox(QStringLiteral("启用本地 MCP HTTP 桥接 (127.0.0.1)"));
    enableCheck->setObjectName(QStringLiteral("mcpEnableCheck"));
    enableCheck->setChecked(mcpBridge->isListening());

    auto* portSpin = new QSpinBox;
    portSpin->setObjectName(QStringLiteral("mcpPortSpin"));
    portSpin->setRange(0, 65535);
    portSpin->setValue(mcpBridge->isListening() ? int(mcpBridge->serverPort()) : 18765);
    portSpin->setSpecialValueText(QStringLiteral("系统自动分配"));

    auto* urlEdit = new QLineEdit(mcpBridge->endpointUrl());
    urlEdit->setObjectName(QStringLiteral("mcpEndpointUrl"));
    urlEdit->setReadOnly(true);

    auto* tokenEdit = new QLineEdit(mcpBridge->bearerToken());
    tokenEdit->setObjectName(QStringLiteral("mcpBearerToken"));
    tokenEdit->setReadOnly(true);
    auto* copyTokenBtn = new QPushButton(QStringLiteral("复制 Token"));
    copyTokenBtn->setObjectName(QStringLiteral("mcpCopyTokenButton"));
    auto* regenBtn = new QPushButton(QStringLiteral("重置 Token"));
    regenBtn->setObjectName(QStringLiteral("mcpRegenTokenButton"));
    auto* tokenRowWidget = new QWidget;
    auto* tokenRow = new QHBoxLayout(tokenRowWidget);
    tokenRow->setContentsMargins(0, 0, 0, 0);
    tokenRow->setSpacing(7);
    tokenRow->addWidget(tokenEdit, 1);
    tokenRow->addWidget(copyTokenBtn);
    tokenRow->addWidget(regenBtn);

    auto* pinCombo = new QComboBox;
    pinCombo->setObjectName(QStringLiteral("mcpPinnedSessionCombo"));
    pinCombo->addItem(QStringLiteral("按调用方 sessionId 指定（绑定当前工程 %1）").arg(projectId), QString());
    for (int i = 0; i < sessionTabCount; ++i) {
        const QString sid = QStringLiteral("%1:tab-%2").arg(projectId).arg(i + 1);
        pinCombo->addItem(QStringLiteral("仅锁定至 %1（拒绝跨会话/跨工程访问）").arg(sid), sid);
    }
    if (!mcpBridge->pinnedSessionId().isEmpty() && pinCombo->findData(mcpBridge->pinnedSessionId()) < 0) {
        pinCombo->addItem(QStringLiteral("已锁定历史工程会话：%1（当前已隔离阻断）").arg(mcpBridge->pinnedSessionId()),
                          mcpBridge->pinnedSessionId());
    }
    const int pinIdx = pinCombo->findData(mcpBridge->pinnedSessionId());
    if (pinIdx >= 0) pinCombo->setCurrentIndex(pinIdx);

    auto* redactCheck = new QCheckBox(QStringLiteral("自动脱敏敏感凭据（Authorization / Token / Password / Cookie，覆盖 UTF-8、HEX 与解析字段）"));
    redactCheck->setObjectName(QStringLiteral("mcpRedactSensitiveCheck"));
    redactCheck->setChecked(mcpBridge->redactSensitive());

    auto* writeCheck = new QCheckBox(QStringLiteral("允许 AI 执行写操作 send_payload（默认关闭，谨慎开启）"));
    writeCheck->setObjectName(QStringLiteral("mcpAllowWriteCheck"));
    writeCheck->setChecked(mcpBridge->allowWriteTools());

    form->addRow(enableCheck);
    form->addRow(QStringLiteral("监听端口（仅绑定 127.0.0.1）"), portSpin);
    form->addRow(QStringLiteral("MCP 端点地址"), urlEdit);
    form->addRow(QStringLiteral("Authorization Bearer Token"), tokenRowWidget);
    form->addRow(QStringLiteral("会话与工程隔离策略"), pinCombo);
    form->addRow(redactCheck);
    form->addRow(writeCheck);
    l->addLayout(form);

    auto* auditTitle = new QLabel(QStringLiteral("最近调用审计日志"));
    auditTitle->setObjectName(QStringLiteral("mcpAuditTitle"));
    auditTitle->setProperty("small", true);
    l->addWidget(auditTitle);

    auto* auditView = new QPlainTextEdit;
    auditView->setObjectName(QStringLiteral("mcpAuditLog"));
    auditView->setReadOnly(true);
    auditView->setFont(design::font(11, true));
    auditView->setPlainText(mcpBridge->auditLog().join('\n'));
    l->addWidget(auditView, 1);

    auto* errLbl = new QLabel;
    errLbl->setObjectName(QStringLiteral("mcpDialogError"));
    errLbl->setProperty("error", true);
    errLbl->setWordWrap(true);
    l->addWidget(errLbl);

    auto syncState = [&] {
        portSpin->setEnabled(!mcpBridge->isListening());
        urlEdit->setText(mcpBridge->endpointUrl());
        auditView->setPlainText(mcpBridge->auditLog().join('\n'));
        if (onStateChanged) onStateChanged();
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

} // namespace portbridge::ui
