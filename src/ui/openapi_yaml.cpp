#include "openapi_yaml.hpp"
#include "openapi_document.hpp"
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringDecoder>
#include <cmath>
#include <sstream>
#include <vector>
#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/exceptions.h>
#include <yaml-cpp/parser.h>
namespace portbridge::openapi {
namespace {
class Events final : public YAML::EventHandler {
  struct Frame {
    bool map;
    QJsonObject object;
    QJsonArray array;
    QString key;
    bool expectingKey = true;
  };
  std::vector<Frame> frames;
  int nodes = 0, documents = 0;
  qsizetype strings = 0;
  void fail(const char *message) { throw std::runtime_error(message); }
  void budget(const QString &value = {}) {
    if (++nodes > 50000 || (strings += value.toUtf8().size()) > DocumentLimit)
      fail("YAML exceeds node/string budget");
  }
  bool key() const {
    return !frames.empty() && frames.back().map && frames.back().expectingKey;
  }
  void append(QJsonValue value) {
    if (frames.empty()) {
      result = value;
      return;
    }
    auto &f = frames.back();
    if (f.map) {
      if (f.expectingKey)
        fail("YAML mapping keys must be strings");
      f.object[f.key] = value;
      f.expectingKey = true;
    } else
      f.array.append(value);
  }
  void start(bool map, const std::string &tag) {
    budget();
    if (key())
      fail("YAML compound mapping keys are unsupported");
    if (frames.size() >= 32)
      fail("YAML nesting exceeds 32 levels");
    const auto expected =
        map ? "tag:yaml.org,2002:map" : "tag:yaml.org,2002:seq";
    if (tag != "?" && tag != "!" && !tag.empty() && tag != expected)
      fail("YAML custom tags are unsupported");
    frames.push_back(Frame{map, {}, {}, {}, true});
  }

public:
  QJsonValue result;
  void OnDocumentStart(const YAML::Mark &) override {
    if (++documents > 1)
      fail("Multiple YAML documents are unsupported");
  }
  void OnDocumentEnd() override {}
  void OnNull(const YAML::Mark &, YAML::anchor_t) override {
    budget();
    if (key())
      fail("YAML null keys are unsupported");
    append(QJsonValue(QJsonValue::Null));
  }
  void OnAlias(const YAML::Mark &, YAML::anchor_t) override {
    fail("YAML aliases are unsupported; expand them before importing");
  }
  void OnScalar(const YAML::Mark &, const std::string &tag, YAML::anchor_t,
                const std::string &value) override {
    QStringDecoder decoder(QStringDecoder::Utf8);
    const QString text =
        decoder(QByteArray(value.data(), qsizetype(value.size())));
    if (decoder.hasError())
      fail("YAML must contain valid UTF-8");
    budget(text);
    if (key()) {
      auto &f = frames.back();
      if (text == "<<")
        fail("YAML merge keys are unsupported");
      if (f.object.contains(text))
        fail("YAML duplicate mapping key");
      f.key = text;
      f.expectingKey = false;
      return;
    }
    if (tag == "!" || tag == "tag:yaml.org,2002:str") {
      append(text);
      return;
    }
    if (tag != "?" && !tag.empty() && tag != "tag:yaml.org,2002:bool" &&
        tag != "tag:yaml.org,2002:int" && tag != "tag:yaml.org,2002:float" &&
        tag != "tag:yaml.org,2002:null")
      fail("YAML custom tags are unsupported");
    if (text == "true" || text == "True" || text == "TRUE") {
      append(true);
      return;
    }
    if (text == "false" || text == "False" || text == "FALSE") {
      append(false);
      return;
    }
    if (text == "null" || text == "Null" || text == "NULL" || text == "~") {
      append(QJsonValue(QJsonValue::Null));
      return;
    }
    static const QRegularExpression number(
        "^[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?$");
    if (number.match(text).hasMatch()) {
      bool ok = false;
      const auto n = text.toDouble(&ok);
      if (!ok || !std::isfinite(n))
        fail("YAML number is not finite");
      bool integer = false;
      const auto i = text.toLongLong(&integer);
      append(integer ? QJsonValue(i) : QJsonValue(n));
      return;
    }
    if (tag != "?" && !tag.empty())
      fail("YAML explicit scalar type is invalid");
    if (text.compare(".nan", Qt::CaseInsensitive) == 0 ||
        text.contains(QRegularExpression(
            "^[+-]?\\.inf$", QRegularExpression::CaseInsensitiveOption)))
      fail("YAML non-finite numbers are unsupported");
    append(text);
  }
  void OnSequenceStart(const YAML::Mark &, const std::string &tag,
                       YAML::anchor_t, YAML::EmitterStyle::value) override {
    start(false, tag);
  }
  void OnMapStart(const YAML::Mark &, const std::string &tag, YAML::anchor_t,
                  YAML::EmitterStyle::value) override {
    start(true, tag);
  }
  void OnSequenceEnd() override {
    const auto f = std::move(frames.back());
    frames.pop_back();
    append(f.array);
  }
  void OnMapEnd() override {
    auto f = std::move(frames.back());
    frames.pop_back();
    if (!f.expectingKey)
      fail("YAML mapping missing value");
    append(f.object);
  }
};
} // namespace
QJsonObject structuredDocument(const QByteArray &bytes, QString *error) {
  error->clear();
  if (bytes.size() > DocumentLimit) {
    *error = QStringLiteral("文档超过8MiB。");
    return {};
  }
  QJsonParseError parse;
  const auto json = QJsonDocument::fromJson(bytes, &parse);
  if (parse.error == QJsonParseError::NoError) {
    if (!json.isObject())
      *error = QStringLiteral("接口定义须为对象。");
    return json.object();
  }
  // A malformed JSON object must not be silently interpreted as YAML.
  if (bytes.trimmed().startsWith('{') || bytes.trimmed().startsWith('[')) {
    *error = QStringLiteral("JSON格式无效：") + parse.errorString();
    return {};
  }
  QStringDecoder decoder(QStringDecoder::Utf8);
  const QString decoded = decoder(bytes);
  Q_UNUSED(decoded);
  if (decoder.hasError()) {
    *error = QStringLiteral("YAML须使用UTF-8编码。");
    return {};
  }
  try {
    std::istringstream input(
        std::string(bytes.constData(), size_t(bytes.size())));
    YAML::Parser parser(input);
    Events handler;
    if (!parser.HandleNextDocument(handler))
      throw std::runtime_error("YAML document is empty");
    if (parser.HandleNextDocument(handler))
      throw std::runtime_error("Multiple YAML documents are unsupported");
    if (!handler.result.isObject())
      throw std::runtime_error("YAML definition must be a mapping");
    const auto result = handler.result.toObject();
    if (QJsonDocument(result).toJson(QJsonDocument::Compact).size() >
        DocumentLimit)
      throw std::runtime_error("Converted YAML exceeds 8 MiB");
    return result;
  } catch (const std::exception &failure) {
    *error =
        QStringLiteral("YAML无法读取：") + QString::fromUtf8(failure.what());
    return {};
  }
}
} // namespace portbridge::openapi
