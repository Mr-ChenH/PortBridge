#pragma once
#include <QFontMetrics>
#include <QPainter>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
namespace portbridge {
// Group headings occupy the first request row, preserving one item per request.
class HttpRequestLibraryDelegate final : public QStyledItemDelegate {
public:
  static constexpr int FolderRole = Qt::UserRole + 1;
  static constexpr int HeadingRole = Qt::UserRole + 2;
  explicit HttpRequestLibraryDelegate(QObject *parent)
      : QStyledItemDelegate(parent) {}
  void paint(QPainter *painter, const QStyleOptionViewItem &option,
             const QModelIndex &index) const override {
    auto row = option;
    const auto heading = index.data(HeadingRole).toString();
    if (!heading.isEmpty()) {
      const int height = option.fontMetrics.height() + 12;
      QRect section = option.rect;
      section.setHeight(height);
      painter->save();
      painter->fillRect(section, option.palette.base());
      painter->setPen(option.palette.color(QPalette::Text));
      auto font = option.font;
      font.setBold(true);
      painter->setFont(font);
      painter->drawText(section.adjusted(6, 0, -6, 0), Qt::AlignVCenter,
                        QFontMetrics(font).elidedText(heading, Qt::ElideRight,
                                                      section.width() - 12));
      painter->restore();
      row.rect.setTop(row.rect.top() + height);
    }
    QStyledItemDelegate::paint(painter, row, index);
  }
};
} // namespace portbridge
