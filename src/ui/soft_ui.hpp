#pragma once
#include <QColor>
#include <QPainter>
#include <QWidget>

namespace portbridge::design::soft {
struct Colors {
    QColor background, surface, well, raised, side, border, divider;
    QColor ink, muted, accent, selection, light, shade;
    QColor accentInk, disabled, error, warning;
};
Colors colors(bool dark);
QPalette palette(QPalette base, bool dark);
// Converts legacy page colors once at theme application, never during paint.
QString restyle(const QString &stylesheet, bool dark);
QString chrome(bool dark);
void enable(QWidget *root, bool dark);
bool isDark(const QWidget *widget);
// Shared restrained panel treatment. Native control labels keep their full area.
void surface(QPainter &painter, const QRectF &bounds, bool dark,
             bool recessed = false, qreal hover = 0, bool primary = false,
             bool focused = false, qreal radius = 14, qreal spread = 8);
class Panel final : public QWidget {
public:
    explicit Panel(QWidget *parent = nullptr) : QWidget(parent) {}
protected:
    void paintEvent(QPaintEvent *) override;
};
} // namespace portbridge::design::soft
