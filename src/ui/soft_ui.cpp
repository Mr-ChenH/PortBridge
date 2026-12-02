#include "soft_ui.hpp"
#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QFocusEvent>
#include <QHash>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyleFactory>
#include <QStyleOptionButton>
#include <QStyleOptionToolButton>
#include <QToolButton>
#include <QImage>
#include <QTemporaryDir>
#include <QVariantAnimation>
#include <algorithm>
#include <cmath>

namespace portbridge::design::soft {
Colors colors(bool dark) {
    return dark ? Colors{"#1c1c1e", "#2c2c2e", "#242426", "#3a3a3c", "#232326",
                         "#545458", "#3a3a3c", "#f5f5f7", "#98989d", "#0a84ff",
                         "#264f78", "#636366", "#121214", "#dceeff", "#8e8e93",
                         "#ff453a", "#ff9f0a"}
                : Colors{"#f2f2f7", "#ffffff", "#fafafa", "#f5f5f7", "#e9e9ee",
                         "#c7c7cc", "#d1d1d6", "#1d1d1f", "#5c5c60", "#007aff",
                         "#d6eaff", "#ffffff", "#a1a1a6", "#ffffff", "#8e8e93",
                         "#ff3b30", "#a05a00"};
}
QPalette palette(QPalette base, bool dark) {
    const auto c = colors(dark);
    for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const bool disabled = group == QPalette::Disabled;
        for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
            base.setColor(group, role, disabled ? c.disabled : c.ink);
        base.setColor(group, QPalette::PlaceholderText, c.muted);
        base.setColor(group, QPalette::Window, c.surface);
        base.setColor(group, QPalette::Base, c.well);
        base.setColor(group, QPalette::AlternateBase, c.surface);
        base.setColor(group, QPalette::Button, c.raised);
        base.setColor(group, QPalette::Highlight, c.selection);
        base.setColor(group, QPalette::HighlightedText, c.ink);
        base.setColor(group, QPalette::Accent, c.accent);
        base.setColor(group, QPalette::Link, c.accent);
        base.setColor(group, QPalette::LinkVisited, c.accent);
        base.setColor(group, QPalette::Light, c.light);
        base.setColor(group, QPalette::Midlight, c.raised);
        base.setColor(group, QPalette::Mid, c.border);
        base.setColor(group, QPalette::Dark, c.border);
        base.setColor(group, QPalette::Shadow, c.shade);
        base.setColor(group, QPalette::ToolTipBase, c.raised);
        base.setColor(group, QPalette::ToolTipText, c.ink);
    }
    return base;
}
bool isDark(const QWidget *widget) {
    for (auto *w = widget; w; w = w->parentWidget())
        if (w->property("darkTheme").isValid())
            return w->property("darkTheme").toBool();
    return false;
}
QString restyle(const QString &stylesheet, bool dark) {
    const auto c = colors(dark);
    const QHash<QString, QColor> replacements{
        {"#101416", c.background}, {"#101719", c.well}, {"#111719", c.well},
        {"#111619", c.background}, {"#14191c", c.side},
        {"#171c1f", c.surface}, {"#171f22", c.surface}, {"#1d2428", c.raised},
        {"#1d282b", c.raised}, {"#202a2f", c.raised}, {"#24302f", c.raised},
        {"#243033", c.raised}, {"#2b3438", c.border}, {"#354249", c.border},
        {"#344348", c.border}, {"#39484e", c.border}, {"#232b2f", c.divider},
        {"#21352f", c.selection}, {"#28433b", c.selection}, {"#243c35", c.selection},
        {"#edf1f1", c.background}, {"#f6f8f8", c.background}, {"#f4f7f7", c.background},
        {"#f7f9f9", c.side}, {"#ffffff", c.raised}, {"#f3f6f6", c.surface},
        {"#f4f7f6", c.background}, {"#eef4f5", c.surface}, {"#f2f6f6", c.surface},
        {"#edf5f1", c.surface}, {"#d5dfe1", c.border}, {"#ccd9de", c.border},
        {"#c5d0d4", c.border}, {"#e7eded", c.divider}, {"#e3f1eb", c.selection},
        {"#e0f0eb", c.selection}, {"#d5eee5", c.selection}, {"#dff1e9", c.selection},
        {"#85dec4", c.accent}, {"#176e58", c.accent}, {"#23745f", c.accent},
        {"#e5edee", c.ink}, {"#e7f0f2", c.ink}, {"#213336", c.ink}, {"#163039", c.ink},
        {"#b5c4cb", c.muted}, {"#435960", c.muted}, {"#a9bac2", c.muted}, {"#536c77", c.muted},
        {"#a4b6be", c.disabled}, {"#536b75", c.disabled},
        {"#142721", c.accentInk}, {"#10221d", c.accentInk}, {"#10221c", c.accentInk},
        {"#ed9693", c.error}, {"#b04040", c.error}, {"#ef7e7e", c.error}, {"#a93731", c.error}};
    static const QRegularExpression hex(QStringLiteral("#[0-9a-fA-F]{6}\\b"));
    QString result;
    qsizetype position = 0;
    auto it = hex.globalMatch(stylesheet);
    while (it.hasNext()) {
        const auto match = it.next();
        result += stylesheet.mid(position, match.capturedStart() - position);
        const auto key = match.captured().toLower();
        result += replacements.contains(key) ? replacements.value(key).name() : match.captured();
        position = match.capturedEnd();
    }
    result += stylesheet.mid(position);
    return result;
}
namespace {
QString checkmarkImage() {
    static QTemporaryDir directory;
    static QString path;
    if(path.isEmpty()) {
        path=directory.filePath("checked.png");
        QImage image(32,32,QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::white,3.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawLine(QPointF(7,16),QPointF(13,22));
        p.drawLine(QPointF(13,22),QPointF(25,9));
        p.end();
        image.save(path);
    }
    return path;
}
}
QString chrome(bool dark) {
    const auto c = colors(dark);
    // No CSS box-shadow: actual dual shadows are painted by surface().
    QString result=QStringLiteral(R"CSS(
QDialog {background:%2;}
QLabel {background:transparent;}
QPushButton,QToolButton {background:transparent;border-radius:6px;}
QPushButton[navigation=true] {padding:0 9px;}
QLineEdit,QComboBox,QSpinBox,QDoubleSpinBox {
 background:%3;border:1px solid %4;border-radius:6px;
 color:%6;selection-background-color:%7;selection-color:%6;}
QPlainTextEdit,QTextEdit {background:%3;color:%6;border:1px solid %4;border-radius:6px;}
QAbstractSpinBox QLineEdit {background:transparent;border:0;border-radius:0;padding:0;min-height:0;}
QLineEdit:disabled,QComboBox:disabled,QSpinBox:disabled,QDoubleSpinBox:disabled,QAbstractSpinBox QLineEdit:disabled {color:%9;placeholder-text-color:%9;}
QCheckBox {spacing:7px;}
QCheckBox::indicator {width:16px;height:16px;border:1px solid %9;border-radius:3px;background:%3;}
QCheckBox::indicator:checked {background:%8;border-color:%8;image:url("%11");}
QCheckBox::indicator:checked:disabled {background:%9;border-color:%9;}
QCheckBox:focus {outline:1px solid %8;}
QRadioButton::indicator:checked {background:%8;border:1px solid %8;border-radius:8px;}
QToolTip {background:%1;color:%6;border:1px solid %4;}
QMenu::item:disabled {color:%9;}
QLabel[error=true] {color:%10;}
#httpProjectSettingsDialog QLineEdit:focus,QDialog[httpConfiguration=true] QLineEdit:focus {border-color:%8;}
QLineEdit:focus,QComboBox:focus,QSpinBox:focus,QDoubleSpinBox:focus,QPlainTextEdit:focus,QTextEdit:focus {border:1px solid %8;}
QGroupBox {border:1px solid %4;border-radius:8px;}
QTabBar::tab {background:transparent;border-radius:0;}
QTabBar::tab:selected {background:transparent;color:%6;border-bottom:2px solid %8;}
QToolButton#expandComposer {background:transparent;border:0;}
QFrame[softSeparator=true] {background:%4;}
QHeaderView::section {background:%1;color:%9;border-bottom-color:%4;}
QTableView,QTreeView,QListWidget {gridline-color:%4;selection-background-color:%7;selection-color:%6;}
QScrollBar::handle:vertical,QScrollBar::handle:horizontal {background:%4;border-radius:3px;}
QMenu {background:%1;border:1px solid %4;border-radius:8px;padding:6px;}
QMenu::item:selected {background:%7;color:%6;border-radius:6px;}
#httpSettingsCard {background:transparent;}
#httpSettingsCard QLabel,#httpSettingsCard QScrollArea,#httpSettingsCard QScrollArea > QWidget,#httpSettingsCard QScrollArea > QWidget > QWidget {background:transparent;}
#appHeader {background:%2;border-bottom:1px solid %4;}
#activityRail {background:%2;border:0;}
#workspaceProtocolBar {background:%2;}
#metricsStrip,#composer,#dataToolbar {border:0;}
#modeSwitch {border-radius:6px;}
#connectionState,#railAvatar {border-radius:5px;}
#sendEditor {border-radius:6px;}
QToolButton#httpDocumentationMode,QToolButton#httpDebugMode {border-radius:6px;}
QToolButton#httpDocumentationMode:checked,QToolButton#httpDebugMode:checked {background:%7;border-bottom:0;}
)CSS");
    const QStringList values{c.surface.name(),c.background.name(),c.well.name(),c.border.name(),
                             c.light.name(),c.ink.name(),c.selection.name(),c.accent.name(),
                             c.muted.name(),c.error.name(),checkmarkImage()};
    for(int i=values.size();i>0;--i)result.replace("%"+QString::number(i),values[i-1]);
    return result;
}
void surface(QPainter &p, const QRectF &bounds, bool dark, bool recessed,
             qreal hover, bool primary, bool focused, qreal radius, qreal spread) {
    if (bounds.width() < 4 || bounds.height() < 4)
        return;
    Q_UNUSED(spread);
    // Content owns the full rectangle. A panel never shrinks its background
    // beneath labels or allocates space for decorative shadow lobes.
    const auto c=colors(dark);
    const QRectF r=bounds.adjusted(1,1,-1,-1);
    radius=std::min(qreal(8),std::min(radius,r.height()/2));
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QColor base=primary?c.accent:recessed?c.selection:c.surface;
    if(hover>0&&!primary&&!recessed)base=dark?base.lighter(100+qRound(hover*8)):base.darker(100+qRound(hover*3));
    p.setBrush(base);
    p.setPen(QPen(focused?c.accent:c.border,focused?1.5:1));
    p.drawRoundedRect(r,radius,radius);
    if(focused&&primary){
        p.setPen(QPen(c.accentInk,1,Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r.adjusted(3,3,-3,-3),std::max(qreal(2),radius-2),std::max(qreal(2),radius-2));
    }
    p.restore();
}
namespace {
void nativeAccent(QWidget *widget, bool dark) {
    auto current=widget->palette();
    auto updated=current;
    const auto c=colors(dark);
    for(auto group:{QPalette::Active,QPalette::Inactive,QPalette::Disabled}){
        updated.setColor(group,QPalette::Accent,c.accent);
        updated.setColor(group,QPalette::Highlight,c.selection);
        updated.setColor(group,QPalette::HighlightedText,c.ink);
        updated.setColor(group,QPalette::Link,c.accent);
        updated.setColor(group,QPalette::LinkVisited,c.accent);
    }
    if(updated!=current)widget->setPalette(updated);
}
bool themed(const QWidget *widget) {
    for(auto* parent=widget;parent;parent=parent->parentWidget())
        if(parent->property("softUi").toBool())return true;
    return false;
}
class Controller final : public QObject {
    QHash<QAbstractButton *, QVariantAnimation *> animations;
    QStyle* labelStyle=nullptr;
    bool eligible(const QAbstractButton *b) const {
        if ((!qobject_cast<const QPushButton *>(b) && !qobject_cast<const QToolButton *>(b)) ||
            b->property("softCustomPaint").toBool() || b->property("textAction").toBool() ||
            b->property("section").toBool() || b->property("quickMenu").toBool() ||
            b->objectName() == "advancedSettings")
            return false;
        for (auto *w = b->parentWidget(); w; w = w->parentWidget())
            if (w->property("softUi").toBool())
                return true;
        return false;
    }
    void animate(QAbstractButton *b, bool enter) {
        auto *animation = animations.value(b);
        if (!animation) {
            animation = new QVariantAnimation(b);
            animation->setDuration(180);
            animation->setEasingCurve(QEasingCurve::OutCubic);
            animations.insert(b, animation);
            connect(animation, &QVariantAnimation::valueChanged, b, [b] { b->update(); });
            connect(b, &QObject::destroyed, this, [this, b] { animations.remove(b); });
        }
        const auto value = animation->currentValue().isValid() ? animation->currentValue().toReal() : 0;
        animation->stop();
        animation->setStartValue(value);
        animation->setEndValue(enter && b->isEnabled() ? 1.0 : 0.0);
        animation->start();
    }
    void paint(QAbstractButton *b) {
        const bool dark = isDark(b);
        const auto c = colors(dark);
        const bool selected=b->isCheckable()&&b->isChecked();
        const bool pressed=b->isDown();
        const bool primary=b->property("primary").toBool()||b->objectName()=="profileDialogSave";
        const bool navigation=b->property("navigation").toBool();
        const bool flat=navigation||b->property("segment").toBool()||b->property("viewTab").toBool()||
                        b->property("rail").toBool()||b->property("iconOnly").toBool()||
                        b->property("quiet").toBool()||b->property("quickChip").toBool()||qobject_cast<QToolButton*>(b);
        const auto *animation=animations.value(b);
        const qreal hover=animation&&b->isEnabled()?animation->currentValue().toReal():0;
        QPainter p(b);
        p.setRenderHint(QPainter::Antialiasing);
        QRectF r=QRectF(b->rect()).adjusted(1,1,-1,-1);
        if(navigation)r.adjust(0,8,0,-8);
        const bool focus=b->hasFocus()&&b->property("softKeyboardFocus").toBool();
        if(!flat||selected||pressed||hover>0||focus){
            QColor fill=primary&&b->isEnabled()?c.accent:selected?c.selection:flat?c.raised:c.surface;
            if(pressed)fill=dark?fill.lighter(115):fill.darker(108);
            else if(hover>0&&!selected)fill=dark?fill.lighter(100+qRound(hover*12)):fill.darker(100+qRound(hover*5));
            p.setBrush(fill);
            p.setPen(!flat?QPen(primary&&b->isEnabled()?c.accent:c.border,1):QPen(Qt::NoPen));
            p.drawRoundedRect(r,6,6);
        }
        if(focus){
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(primary&&b->isEnabled()?c.accentInk:c.accent,1.5,Qt::DashLine));
            p.drawRoundedRect(r.adjusted(2,2,-2,-2),4,4);
        }
        auto palette=b->palette();
        const auto ink=!b->isEnabled()?c.disabled:primary?c.accentInk:c.ink;
        palette.setColor(QPalette::ButtonText,ink);
        palette.setColor(QPalette::Text,ink);
        palette.setColor(QPalette::Disabled,QPalette::ButtonText,c.disabled);
        const int shift=0;
        if (auto *button = qobject_cast<QPushButton *>(b)) {
            QStyleOptionButton option;
            option.initFrom(button);
            option.palette = palette;
            option.text = button->text();
            option.icon = button->icon();
            option.iconSize = button->iconSize();
            option.rect = button->rect().translated(0, shift);
            // Painting changes presentation only; the native hit area is intact.
            option.state &= ~QStyle::State_Sunken;
            if (button->menu())
                option.features |= QStyleOptionButton::HasMenu;
            if(primary&&!option.icon.isNull()){
                auto icon=option.icon.pixmap(button->iconSize());
                QPainter tint(&icon);tint.setCompositionMode(QPainter::CompositionMode_SourceIn);tint.fillRect(icon.rect(),ink);tint.end();
                option.icon=QIcon(icon);
            }
            labelStyle->drawControl(QStyle::CE_PushButtonLabel,&option,&p,button);
        } else if (auto *tool = qobject_cast<QToolButton *>(b)) {
            QStyleOptionToolButton option;
            option.initFrom(tool);
            option.palette = palette;
            option.text = tool->text();
            option.icon = tool->icon();
            option.iconSize = tool->iconSize();
            option.toolButtonStyle = tool->toolButtonStyle();
            option.arrowType = tool->arrowType();
            option.rect = tool->rect().translated(0, shift);
            option.state &= ~QStyle::State_Sunken;
            labelStyle->drawControl(QStyle::CE_ToolButtonLabel,&option,&p,tool);
        }
    }
public:
    explicit Controller(QObject *owner) : QObject(owner),labelStyle(QStyleFactory::create("Fusion")) {labelStyle->setParent(this);}
    bool eventFilter(QObject *object, QEvent *event) override {
        if(event->type()==QEvent::FocusIn){
            if(auto* button=qobject_cast<QAbstractButton*>(object);button&&eligible(button)){
                const auto reason=static_cast<QFocusEvent*>(event)->reason();
                button->setProperty("softKeyboardFocus",reason==Qt::TabFocusReason||reason==Qt::BacktabFocusReason||reason==Qt::ShortcutFocusReason);
                button->update();
            }
        }
        if(event->type()==QEvent::Polish||event->type()==QEvent::PaletteChange){
            if(auto* widget=qobject_cast<QWidget*>(object);widget&&themed(widget))
                nativeAccent(widget,isDark(widget));
            return false;
        }
        // Every other widget/event remains completely native, including tables.
        if (event->type() != QEvent::Paint && event->type() != QEvent::Enter &&
            event->type() != QEvent::Leave && event->type() != QEvent::Hide &&
            event->type() != QEvent::EnabledChange)
            return false;
        auto *button = qobject_cast<QAbstractButton *>(object);
        if (!button || !eligible(button))
            return false;
        if (event->type() == QEvent::Paint) {
            paint(button);
            return true;
        }
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave)
            animate(button, event->type() == QEvent::Enter);
        else if (auto *animation = animations.value(button)) {
            animation->stop();
            animation->setStartValue(0.0);
            animation->setEndValue(0.0);
            button->update();
        }
        return false;
    }
};
}
void enable(QWidget *root, bool dark) {
    root->setProperty("softUi", true);
    root->setProperty("darkTheme", dark);
    root->setPalette(palette(root->palette(), dark));
    // QApplication owns the controller; there are no retained root pointers.
    static QPointer<Controller> controller;
    if (!controller) {
        controller = new Controller(qApp);
        qApp->installEventFilter(controller);
    }
    nativeAccent(root,dark);
    for(auto* widget:root->findChildren<QWidget*>())
        nativeAccent(widget,isDark(widget));
}
void Panel::paintEvent(QPaintEvent *) {
    QPainter p(this);
    surface(p, rect(), isDark(this), false, 0, false, false, 18, 9);
}
} // namespace portbridge::design::soft
