#pragma once

#include "portbridge/types.hpp"
#include "ui/byte_text_preview.hpp"
#include "ui/design_widgets.hpp"
#include "ui/record_model.hpp"
#include "ui/soft_ui.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPersistentModelIndex>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextCursor>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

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

// Self-contained right-hand Byte Detail Inspector Panel (SRP + LoD):
// Encapsulates 4096-byte paginated HEX / ASCII / UTF-8 / GBK rendering, persistent-index caching,
// and full-byte modal inspection without MainWindow reaching across child widget hierarchies.
class ByteInspectorPanel final : public QScrollArea {
public:
    using CurrentRecordFn = std::function<QPair<QPersistentModelIndex, const DataRecord*>()>;

    explicit ByteInspectorPanel(QWidget* parent = nullptr) : QScrollArea(parent) {
        setObjectName(QStringLiteral("byteDetailsScroll"));
        setWidgetResizable(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setFrameShape(QFrame::NoFrame);

        bytesWidget_ = new QWidget;
        bytesWidget_->setObjectName(QStringLiteral("bytePanel"));
        auto* bl = new QVBoxLayout(bytesWidget_);
        bl->setContentsMargins(10, 8, 10, 8);
        bl->setSpacing(6);

        byteSummary_ = new QLabel(QStringLiteral("未选择记录"));
        byteSummary_->setObjectName(QStringLiteral("selectedByteSummary"));
        byteSummary_->setTextFormat(Qt::RichText);
        byteSummary_->setWordWrap(true);
        bl->addWidget(byteSummary_);

        auto* contentHeading = new QHBoxLayout;
        contentHeading->setContentsMargins(0, 0, 0, 0);
        contentHeading->setSpacing(7);
        auto* pageCaption = new QLabel(QStringLiteral("字节页"));
        pageCaption->setTextFormat(Qt::PlainText);
        contentHeading->addWidget(pageCaption);

        bytePage_ = new QSpinBox;
        bytePage_->setObjectName(QStringLiteral("bytePage"));
        bytePage_->setRange(1, 1);
        bytePage_->setValue(1);
        bytePage_->setEnabled(false);
        bytePage_->setAccessibleName(QStringLiteral("完整字节分页，每页 4096 字节"));
        contentHeading->addWidget(bytePage_, 1);

        expandBytes_ = new QPushButton(QStringLiteral("完整查看"));
        expandBytes_->setObjectName(QStringLiteral("expandInspectorBytes"));
        expandBytes_->setAccessibleName(expandBytes_->text());
        expandBytes_->setCursor(Qt::PointingHandCursor);
        expandBytes_->setProperty("compact", true);
        expandBytes_->setFixedHeight(24);
        expandBytes_->setEnabled(false);
        expandBytes_->setToolTip(QStringLiteral("在可缩放弹窗中查看该条记录的完整字节（HEX / ASCII / UTF-8 / GBK，不分页截断）"));
        contentHeading->addWidget(expandBytes_);

        copyBytes_ = new QPushButton(QStringLiteral("复制所选记录完整原始 HEX"));
        copyBytes_->setObjectName(QStringLiteral("copyInspectorBytes"));
        copyBytes_->setAccessibleName(copyBytes_->text());
        copyBytes_->setCursor(Qt::PointingHandCursor);
        copyBytes_->setProperty("iconOnly", true);
        copyBytes_->setFixedSize(24, 24);
        copyBytes_->setEnabled(false);
        contentHeading->addWidget(copyBytes_);
        bl->addLayout(contentHeading);

        views_ = new QTabWidget;
        views_->setObjectName(QStringLiteral("byteFormatTabs"));
        views_->setMinimumHeight(180);
        views_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

        auto byteEditor = [](const char* name) {
            auto* view = new QPlainTextEdit;
            view->setObjectName(QString::fromLatin1(name));
            view->setReadOnly(true);
            view->setLineWrapMode(QPlainTextEdit::NoWrap);
            view->setFont(design::font(12, true));
            return view;
        };

        auto* hexPanel = new QWidget;
        auto* hexLayout = new QHBoxLayout(hexPanel);
        hexLayout->setContentsMargins(0, 4, 0, 0);
        hexLayout->setSpacing(4);
        byteOffsets_ = byteEditor("byteOffsets");
        byteOffsets_->setFixedWidth(48);
        byteOffsets_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        byteOffsets_->setAccessibleName(QStringLiteral("当前页字节偏移"));
        hexLayout->addWidget(byteOffsets_);

        byteView_ = byteEditor("byteInspector");
        byteView_->setAccessibleName(QStringLiteral("完整 HEX，按 4096 字节分页，页内可滚动"));
        hexLayout->addWidget(byteView_, 1);
        views_->addTab(hexPanel, QStringLiteral("HEX"));

        byteAscii_ = byteEditor("byteAscii");
        byteAscii_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        byteAscii_->setAccessibleName(QStringLiteral("完整 ASCII，按 4096 字节分页，页内可滚动；非可打印字节显示点"));
        byteAscii_->setToolTip(QStringLiteral("ASCII 只显示可打印单字节字符；中文请切换 UTF-8 或 GBK 页签。"));
        views_->addTab(byteAscii_, QStringLiteral("ASCII"));

        byteUtf8_ = byteEditor("byteUtf8");
        byteUtf8_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        byteUtf8_->setAccessibleName(QStringLiteral("UTF-8 文本，中文与完整字符分页；无效字节提示编码错误"));
        views_->addTab(byteUtf8_, QStringLiteral("UTF-8"));

        byteGbk_ = byteEditor("byteGbk");
        byteGbk_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        byteGbk_->setAccessibleName(QStringLiteral("GBK (CP936) 文本，适合国内工控与单片机中文输出"));
        views_->addTab(byteGbk_, QStringLiteral("GBK"));

        views_->setTabToolTip(1, QStringLiteral("逐字节 ASCII，中文等非 ASCII 字节显示点"));
        views_->setTabToolTip(2, QStringLiteral("UTF-8 解码，可阅读中文；不改变原始字节"));
        views_->setTabToolTip(3, QStringLiteral("GBK (CP936) 解码，适合 MCU / 工控串口中文"));
        views_->setCurrentIndex(1);
        bl->addWidget(views_, 1);

        byteTextStatus_ = new QLabel(QStringLiteral("中文请查看 UTF-8 或 GBK；ASCII 的点表示非可打印字节。"));
        byteTextStatus_->setObjectName(QStringLiteral("byteTextStatus"));
        byteTextStatus_->setTextFormat(Qt::PlainText);
        byteTextStatus_->setWordWrap(true);
        byteTextStatus_->setProperty("small", true);
        bl->addWidget(byteTextStatus_);

        byteRange_ = new QLabel(QStringLiteral("选择记录后显示字节范围"));
        byteRange_->setObjectName(QStringLiteral("byteRange"));
        byteRange_->setTextFormat(Qt::PlainText);
        byteRange_->setWordWrap(true);
        byteRange_->setProperty("small", true);
        bl->addWidget(byteRange_);

        setWidget(bytesWidget_);

        QObject::connect(byteView_->verticalScrollBar(), &QScrollBar::valueChanged, byteOffsets_->verticalScrollBar(), &QScrollBar::setValue);
        QObject::connect(byteOffsets_->verticalScrollBar(), &QScrollBar::valueChanged, byteView_->verticalScrollBar(), &QScrollBar::setValue);
        QObject::connect(bytePage_, &QSpinBox::valueChanged, this, [this] {
            if (currentRecordProvider_) {
                const auto cur = currentRecordProvider_();
                inspectRecord(cur.first, cur.second, lastDark_);
            }
            revealByteText();
        });
        QObject::connect(views_, &QTabWidget::currentChanged, this, [this](int idx) {
            if (idx == 2) revealByteText();
        });
        QObject::connect(copyBytes_, &QPushButton::clicked, this, [this] {
            if (!currentRecordProvider_) return;
            const auto cur = currentRecordProvider_();
            if (cur.second) QApplication::clipboard()->setText(hexBytes(recordBytes(*cur.second)));
        });
        QObject::connect(expandBytes_, &QPushButton::clicked, this, [this] {
            if (!currentRecordProvider_) return;
            const auto cur = currentRecordProvider_();
            if (!cur.second) return;
            showFullByteDetailDialog(window(), *cur.second, recordDirection(cur.second->direction),
                                     endpointText(cur.second->peer), views_->currentIndex());
        });
    }

    void setCurrentRecordProvider(CurrentRecordFn fn) { currentRecordProvider_ = std::move(fn); }

    void resetState() {
        inspectedOrdinal_ = 0;
        emptyInspectorRendered_ = false;
        inspectedIndex_ = QPersistentModelIndex{};
        inspectedPage_ = 0;
    }

    void inspectRecord(const QPersistentModelIndex& source, const DataRecord* r, bool dark) {
        lastDark_ = dark;
        copyBytes_->setEnabled(r != nullptr);
        expandBytes_->setEnabled(r != nullptr);
        if (!r) {
            if (emptyInspectorRendered_) return;
            emptyInspectorRendered_ = true;
            inspectedIndex_ = QPersistentModelIndex{};
            inspectedPage_ = 0;
            inspectedOrdinal_ = 0;
            {
                const QSignalBlocker block(bytePage_);
                bytePage_->setRange(1, 1);
                bytePage_->setValue(1);
                bytePage_->setSuffix(QStringLiteral(" / 1"));
            }
            bytePage_->setEnabled(false);
            byteSummary_->setText(QStringLiteral("未选择记录"));
            byteSummary_->setToolTip({});
            byteView_->clear();
            byteOffsets_->clear();
            byteAscii_->clear();
            byteUtf8_->clear();
            byteGbk_->clear();
            byteTextStatus_->setText(QStringLiteral("中文请查看 UTF-8 或 GBK；ASCII 的点表示非可打印字节。"));
            byteRange_->setText(QStringLiteral("选择记录后显示预览范围"));
            return;
        }

        emptyInspectorRendered_ = false;
        const int requestedPage = (inspectedOrdinal_ == r->sequence) ? bytePage_->value() : 1;
        if (inspectedIndex_ == source && inspectedPage_ == requestedPage && inspectedDark_ == dark) return;
        inspectedIndex_ = source;
        inspectedPage_ = requestedPage;
        inspectedDark_ = dark;

        const auto raw = recordBytes(*r);
        const int pagesCount = std::max(1, int((raw.size() + 4095) / 4096));
        const bool changedRecord = (inspectedOrdinal_ != r->sequence);
        {
            const QSignalBlocker block(bytePage_);
            bytePage_->setMaximum(pagesCount);
            if (changedRecord) bytePage_->setValue(1);
            bytePage_->setSuffix(QStringLiteral(" / %1").arg(pagesCount));
        }
        inspectedOrdinal_ = r->sequence;
        bytePage_->setEnabled(pagesCount > 1);

        const int offset = (bytePage_->value() - 1) * 4096;
        const int shown = int(std::min<qsizetype>(4096, raw.size() - offset));
        const auto timestamp = QDateTime::fromMSecsSinceEpoch(qint64(r->timestampUs / 1000));
        const QString transportKindLabel =
            r->transport == TransportKind::Udp ? QStringLiteral("UDP 数据报")
            : r->transport == TransportKind::Serial ? QStringLiteral("串口数据帧")
            : QStringLiteral("TCP 数据帧");
        byteSummary_->setText(QStringLiteral("<div style='font-size:12px'><b>#%1 · %2</b> <span style='color:%3'>%4 · 实际长度 %5 B</span></div><div style='font-size:11px;color:%3;margin-top:2px'>%6 · %7</div>")
            .arg(r->sequence, 3, 10, QChar('0'))
            .arg(recordDirection(r->direction), design::soft::colors(dark).muted.name(), transportKindLabel)
            .arg(raw.size())
            .arg(timestamp.toString("hh:mm:ss.zzz"), endpointText(r->peer).toHtmlEscaped()));
        byteSummary_->setToolTip(timestamp.toString(Qt::ISODateWithMs) + '\n' + endpointText(r->peer));

        QString dump, offsets, ascii;
        for (int start = 0; start < shown; start += 8) {
            const auto line = raw.mid(offset + start, std::min(8, shown - start));
            offsets += QStringLiteral("%1\n").arg(offset + start, 4, 16, QChar('0'));
            dump += hexBytes(line) + '\n';
            for (unsigned char ch : line) ascii += (ch >= 32 && ch <= 126) ? QChar(ch) : QChar('.');
        }
        byteView_->setPlainText(dump);
        byteOffsets_->setPlainText(offsets);
        byteAscii_->setPlainText(ascii);

        const auto textPage = byteTextPage(QByteArrayView(raw), offset, shown);
        byteUtf8_->setPlainText(textPage.text);
        const auto gbkPage = gbkTextPage(QByteArrayView(raw), offset, shown);
        byteGbk_->setPlainText(gbkPage.text);

        byteTextStatus_->setText(textPage.invalidUtf8
            ? QStringLiteral("存在无效 UTF-8 字节，显示 \uFFFD；请核对 HEX 或设备编码。")
            : QStringLiteral("UTF-8 文本 · 控制字节用 \\xNN 表示；ASCII 仅显示单字节字符。"));
        byteTextStatus_->setToolTip(QStringLiteral("文本解码字节范围 [%1, %2)；跨页字符完整显示在起始字节所在页，下一页跳过续字节。HEX/ASCII 范围仍严格按 4096 字节分页，复制保持原始字节。")
            .arg(textPage.begin).arg(textPage.end));

        if (changedRecord && !textPage.invalidUtf8 &&
            std::any_of(textPage.text.begin(), textPage.text.end(), [](QChar ch) { return ch.unicode() > 127; })) {
            views_->setCurrentIndex(2);
        } else if (changedRecord && textPage.invalidUtf8 && !gbkPage.invalidUtf8 &&
                   std::any_of(gbkPage.text.begin(), gbkPage.text.end(), [](QChar ch) { return ch.unicode() > 127; })) {
            views_->setCurrentIndex(3);
        }
        if (changedRecord) revealByteText();

        QList<QTextEdit::ExtraSelection> highlights;
        if (shown) {
            QTextEdit::ExtraSelection firstBytes;
            firstBytes.cursor = QTextCursor(byteView_->document());
            firstBytes.cursor.setPosition(std::min(4, shown) * 3 - 1, QTextCursor::KeepAnchor);
            firstBytes.format.setForeground(design::soft::colors(dark).accent);
            firstBytes.format.setFontWeight(QFont::DemiBold);
            highlights.push_back(firstBytes);
        }
        byteView_->setExtraSelections(highlights);

        byteRange_->setText(!shown
            ? QStringLiteral("0 B · 空数据报")
            : pagesCount > 1
                ? QStringLiteral("%1–%2 / %3 B · 第 %4/%5 页，可翻页或点「完整查看」")
                    .arg(offset).arg(offset + shown - 1).arg(raw.size()).arg(bytePage_->value()).arg(pagesCount)
                : QStringLiteral("%1–%2 / %3 B").arg(offset).arg(offset + shown - 1).arg(raw.size()));
        byteRange_->setToolTip(QStringLiteral("每页最多 4096 字节，页内可滚动；点击「完整查看」可在大弹窗中查看全部字节，复制按钮复制完整原始 HEX。"));
    }

private:
    void revealByteText() {
        const auto ordinal = inspectedOrdinal_;
        QTimer::singleShot(0, this, [this, ordinal] {
            if (ordinal && ordinal == inspectedOrdinal_ && views_ && views_->currentIndex() == 2 && bytesWidget_) {
                bytesWidget_->layout()->activate();
                verticalScrollBar()->setValue(byteUtf8_->mapTo(bytesWidget_, QPoint()).y() - 8);
            }
        });
    }

    QWidget* bytesWidget_ = nullptr;
    QLabel *byteSummary_ = nullptr, *byteTextStatus_ = nullptr, *byteRange_ = nullptr;
    QSpinBox* bytePage_ = nullptr;
    QPushButton *expandBytes_ = nullptr, *copyBytes_ = nullptr;
    QTabWidget* views_ = nullptr;
    QPlainTextEdit *byteOffsets_ = nullptr, *byteView_ = nullptr, *byteAscii_ = nullptr, *byteUtf8_ = nullptr, *byteGbk_ = nullptr;
    CurrentRecordFn currentRecordProvider_;
    std::uint64_t inspectedOrdinal_ = 0;
    bool emptyInspectorRendered_ = false;
    QPersistentModelIndex inspectedIndex_;
    int inspectedPage_ = 0;
    bool inspectedDark_ = false;
    bool lastDark_ = true;
};

} // namespace portbridge::ui
