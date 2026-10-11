#pragma once
#include <QByteArray>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QVector>
namespace portbridge::openapi {
constexpr int DocumentLimit = 8 * 1024 * 1024;
struct Operation {
  QString method, path, name;
  QJsonObject documentation;
  QJsonArray pathParameters, query, headers, form;
  int bodyKind = 0;
  QString body;
  QJsonObject auth;
  QStringList warnings;
  bool importable = true;
};
struct Document {
  QString title, version, source, fingerprint;
  QVector<Operation> operations;
  QString error;
  qsizetype metadataBytes = 0;
};
struct ImportOptions {
  QString projectName, environmentName = QStringLiteral("开发环境"), baseUrl,
                       folder;
  bool keepServers = false, noFolders = false;
  bool allowUnconfiguredBaseForMerge = false;
  int serverIndex = 0;
  QJsonObject serverVariables;
};
using ExternalDocuments = QHash<QString, QJsonObject>;
Document parse(const QByteArray &bytes, const QString &source = {},
               const ExternalDocuments &external = {});
QJsonObject project(const Document &document, const QSet<int> &selected,
                    const ImportOptions &options, QString *error);
QString serverUrl(const Operation &operation, const QString &source, int index,
                  const QJsonObject &variables, QString *error);
QString validateDocumentation(const QJsonValue &value);
QString validatePathParameters(const QJsonValue &value);
QString validateSchemaInstance(const QJsonValue &value,
                               const QJsonValue &schema,
                               const QString &path = QStringLiteral("Body"));
QStringList unsupportedSchemaKeywords(const QJsonValue &schema);
QJsonValue safeMetadata(const QJsonValue &value);
QString plainDetails(const QJsonObject &documentation, const QString &section);
QString validBaseUrl(const QString &value);
} // namespace portbridge::openapi
