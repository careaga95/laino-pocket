#include <gtest/gtest.h>

#include <string>

#include "PocketApps.h"

using pocket::AppsDocument;
using pocket::AppsParseResult;

namespace {

AppsParseResult parse(const std::string& json, AppsDocument& document) {
  return pocket::parseAppsDocument(json.data(), json.size(), document);
}

}  // namespace

TEST(PocketApps, ParsesAppsWithItems) {
  AppsDocument document;
  const std::string json = R"({"protocolVersion":1,"generatedAtEpoch":1784559600,"apps":[)"
                           R"({"id":"lotu","label":"Lotu","summary":"2 renovaciones esta semana","items":[)"
                           R"({"title":"Grupo Alfa","subtitle":"Vence 12 dic"},{"title":"Beta"}]},)"
                           R"({"id":"diru","label":"Diru","summary":"Presupuesto al 64 %"}]})";
  ASSERT_EQ(parse(json, document), AppsParseResult::Success);
  ASSERT_EQ(document.appCount, 2);
  const auto* lotu = document.appAt(0);
  ASSERT_NE(lotu, nullptr);
  EXPECT_STREQ(lotu->label, "Lotu");
  EXPECT_EQ(lotu->itemCount, 2);
  EXPECT_STREQ(document.itemAt(*lotu, 0)->subtitle, "Vence 12 dic");
  EXPECT_STREQ(document.itemAt(*lotu, 1)->subtitle, "");
  EXPECT_EQ(document.appAt(1)->itemCount, 0);
  EXPECT_EQ(document.itemAt(*document.appAt(1), 0), nullptr);
}

TEST(PocketApps, ReadsOptionalUrgencyAndIgnoresBadValues) {
  AppsDocument document;
  const std::string json = R"({"protocolVersion":1,"generatedAtEpoch":5,"apps":[)"
                           R"({"id":"ludo","label":"Ludo","summary":"Faltan 2 picks","urgency":2},)"
                           R"({"id":"lotu","label":"Lotu","summary":"x","urgency":7},)"
                           R"({"id":"diru","label":"Diru","summary":"y","urgency":"alta"},)"
                           R"({"id":"hoy","label":"Hoy","summary":"z"}]})";
  ASSERT_EQ(parse(json, document), AppsParseResult::Success);
  EXPECT_EQ(document.appAt(0)->urgency, 2);
  EXPECT_EQ(document.appAt(1)->urgency, 0);
  EXPECT_EQ(document.appAt(2)->urgency, 0);
  EXPECT_EQ(document.appAt(3)->urgency, 0);
}

TEST(PocketApps, AcceptsNoApps) {
  AppsDocument document;
  EXPECT_EQ(parse(R"({"protocolVersion":1,"generatedAtEpoch":5,"apps":[]})", document), AppsParseResult::Success);
  EXPECT_EQ(document.appCount, 0);
}

TEST(PocketApps, RejectsBadDocuments) {
  AppsDocument document;
  EXPECT_EQ(parse(R"({"protocolVersion":2,"generatedAtEpoch":5,"apps":[]})", document),
            AppsParseResult::UnsupportedProtocolVersion);
  EXPECT_EQ(parse(R"({"protocolVersion":1,"generatedAtEpoch":5,"apps":[{"id":"Lotu!","label":"L"}]})", document),
            AppsParseResult::InvalidValue);
  EXPECT_EQ(
      parse(R"({"protocolVersion":1,"generatedAtEpoch":5,"apps":[{"id":"a","label":"A"},{"id":"a","label":"B"}]})",
            document),
      AppsParseResult::DuplicateApp);
  std::string many = R"({"protocolVersion":1,"generatedAtEpoch":5,"apps":[)";
  for (int i = 0; i < 7; ++i)
    many += (i ? "," : "") + std::string(R"({"id":"a)") + std::to_string(i) + R"(","label":"A"})";
  many += "]}";
  EXPECT_EQ(parse(many, document), AppsParseResult::TooManyApps);
  EXPECT_EQ(parse(R"({"protocolVersion":1,"generatedAtEpoch":5,"apps":[{"id":"a","label":")" + std::string(30, 'x') +
                      R"("}]})",
                  document),
            AppsParseResult::TextTooLong);
}
