#pragma once

#include "portbridge/types.hpp"
#include "ui/byte_text_preview.hpp"
#include "ui/design_widgets.hpp"
#include "ui/record_model.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace portbridge::ui {

inline void showFullByteDetailDialog(QWidget* parent, const DataRecord& record,
                                     const QString& directionLabel,
                                     const QString& peerLabel,
                                     int initialTabIndex) {
    const auto raw = recordBytes(record);
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("byteDetailDialog"));
    dlg.setWindowTitle(QStringLiteral("完整字节详情 · #%1 (%2 B)").arg(record.sequence, 3, 10, QChar('0')).arg(raw.size()));
    dlg.resize(780, 540);
    auto* dl = new QVBoxLayout(&dlg);
    dl->setContentsMargins(14, 12, 14, 12);
    dl->setSpacing(8);

    const auto ts = QDateTime::fromMSecsSinceEpoch(qint64(record.timestampUs / 1000));
    auto* meta = new QLabel(QStringLiteral("记录 #%1 · %2 · %3 · %4 · 共 %5 字节")
                                .arg(record.sequence, 3, 10, QChar('0'))
                                .arg(directionLabel, ts.toString("hh:mm:ss.zzz"), peerLabel)
                                .arg(raw.size()));
    meta->setWordWrap(true);
    dl->addWidget(meta);

    auto* fullTabs = new QTabWidget;
    auto makeEditor = [&](bool wrap) {
        auto* e = new QPlainTextEdit;
        e->setReadOnly(true);
        e->setFont(design::font(12, true));
        e->setLineWrapMode(wrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
        return e;
    };

    constexpr qsizetype maxFullDisplay = 256 * 1024;
    const qsizetype displayLen = std::min<qsizetype>(raw.size(), maxFullDisplay);
    QString fullHex, fullAscii;
    fullHex.reserve(int(displayLen * 4));
    fullAscii.reserve(int(displayLen));
    for (qsizetype pos = 0; pos < displayLen; pos += 16) {
        const auto chunk = raw.mid(int(pos), int(std::min<qsizetype>(16, displayLen - pos)));
        fullHex += QStringLiteral("%1  %2\n").arg(pos, 6, 16, QChar('0')).arg(hexBytes(chunk));
        for (unsigned char ch : chunk) fullAscii += ch >= 32 && ch <= 126 ? QChar(ch) : QChar('.');
    }
    auto* eHex = makeEditor(false);
    eHex->setPlainText(fullHex);
    fullTabs->addTab(eHex, QStringLiteral("HEX (16B/行)"));

    auto* eAscii = makeEditor(true);
    eAscii->setPlainText(fullAscii);
    fullTabs->addTab(eAscii, QStringLiteral("ASCII"));

    auto* eUtf8 = makeEditor(true);
    eUtf8->setPlainText(byteTextPage(QByteArrayView(raw), 0, displayLen).text);
    fullTabs->addTab(eUtf8, QStringLiteral("UTF-8"));

    auto* eGbk = makeEditor(true);
    eGbk->setPlainText(gbkTextPage(QByteArrayView(raw), 0, displayLen).text);
    fullTabs->addTab(eGbk, QStringLiteral("GBK"));

    fullTabs->setCurrentIndex(std::clamp(initialTabIndex, 0, fullTabs->count() - 1));
    dl->addWidget(fullTabs, 1);

    if (raw.size() > maxFullDisplay) {
        auto* warn = new QLabel(QStringLiteral("注：该记录共 %1 字节，弹窗预览前 256 KiB；点击「复制完整 HEX」可获取全部字节。").arg(raw.size()));
        warn->setWordWrap(true);
        dl->addWidget(warn);
    }

    auto* footerRow = new QHBoxLayout;
    footerRow->addStretch();
    auto* copyCur = new QPushButton(QStringLiteral("复制当前页签内容"));
    auto* copyAllHex = new QPushButton(QStringLiteral("复制完整 HEX"));
    auto* closeBtn = new QPushButton(QStringLiteral("关闭"));
    footerRow->addWidget(copyCur);
    footerRow->addWidget(copyAllHex);
    footerRow->addWidget(closeBtn);
    dl->addLayout(footerRow);

    QObject::connect(copyCur, &QPushButton::clicked, &dlg, [fullTabs] {
        if (auto* e = qobject_cast<QPlainTextEdit*>(fullTabs->currentWidget()))
            QApplication::clipboard()->setText(e->toPlainText());
    });
    QObject::connect(copyAllHex, &QPushButton::clicked, &dlg, [raw] {
        QApplication::clipboard()->setText(hexBytes(raw));
    });
    QObject::connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    dlg.exec();
}

} // namespace portbridge::ui
