#pragma once
#include <QJsonArray>
#include <QJsonObject>
namespace portbridge::openapi {
struct MergePlan {
  QJsonArray requests, changes;
  QString error;
  QJsonArray conflicts;
  int added = 0, updated = 0, unchanged = 0, retained = 0;
  int removed = 0, unavailable = 0, unselected = 0;
};
// A match replaces documentation only. Executable request fields remain local.
MergePlan mergePlan(const QJsonArray &existing, const QString &projectId,
                    const QJsonObject &incoming);
} // namespace portbridge::openapi
