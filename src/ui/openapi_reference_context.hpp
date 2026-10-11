#pragma once
#include <QJsonValue>
#include <QString>
namespace portbridge::openapi {
enum class ReferenceContext {
  Ordinary,
  Schema,
  SchemaMap,
  ReferenceMap,
  ExamplesMap,
  ExampleObject,
  Literal
};
inline ReferenceContext referenceChildContext(ReferenceContext parent,
                                              const QString &key,
                                              const QJsonValue &value,
                                              bool legacy = false) {
  if (parent == ReferenceContext::Literal)
    return ReferenceContext::Literal;
  if (parent == ReferenceContext::SchemaMap)
    return ReferenceContext::Schema;
  if (parent == ReferenceContext::ReferenceMap)
    return ReferenceContext::Ordinary;
  if (parent == ReferenceContext::ExamplesMap)
    return ReferenceContext::ExampleObject;
  if (key == "example" || key == "default" || key == "const" || key == "enum" ||
      key.startsWith("x-") ||
      (parent == ReferenceContext::ExampleObject && key == "value"))
    return ReferenceContext::Literal;
  if (key == "examples")
    return legacy || parent == ReferenceContext::Schema || value.isArray()
               ? ReferenceContext::Literal
               : ReferenceContext::ExamplesMap;
  if (key == "schemas" || key == "properties" || key == "patternProperties" ||
      key == "definitions" || key == "$defs" || key == "dependentSchemas")
    return ReferenceContext::SchemaMap;
  if (key == "schema" || key == "items" || key == "prefixItems" ||
      key == "additionalProperties" || key == "unevaluatedProperties" ||
      key == "contains" || key == "propertyNames" ||
      key == "unevaluatedItems" || key == "allOf" || key == "anyOf" ||
      key == "oneOf" || key == "not" || key == "if" || key == "then" ||
      key == "else")
    return ReferenceContext::Schema;
  if (value.isObject() &&
      (key == "paths" || key == "parameters" || key == "responses" ||
       key == "requestBodies" || key == "headers" || key == "links" ||
       key == "callbacks" || key == "securitySchemes" ||
       key == "securityDefinitions"))
    return ReferenceContext::ReferenceMap;
  return ReferenceContext::Ordinary;
}
} // namespace portbridge::openapi
