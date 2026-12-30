//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/json.h"

#include <gtest/gtest.h>

namespace argus::mcp {
namespace {

std::string again(std::string_view text) {
  std::string error;
  const auto value = parse_json(text, error);
  return value ? write_json(*value) : "refused: " + error;
}

// Whatever was valid comes back compact, numbers as they were written.
TEST(Json, RoundTripsCompactly) {
  EXPECT_EQ(again(" { \"a\" : [ 1 , -2.5e3 , true , false , null , \"x\" ] , \"b\" : { } } \n"), "{\"a\":[1,-2.5e3,true,false,null,\"x\"],\"b\":{}}");
  EXPECT_EQ(again("[1.0,-0,2E+3,0.5e-1,[]]"), "[1.0,-0,2E+3,0.5e-1,[]]");
  EXPECT_EQ(again("\"\""), "\"\"");
  EXPECT_EQ(again("12345678901234567890123"), "12345678901234567890123");
  EXPECT_EQ(again("{\"a\":1,\"a\":2}"), "{\"a\":1,\"a\":2}");
}

TEST(Json, DecodesEscapes) {
  std::string error;
  const auto value = parse_json(R"("\"\\\/\b\f\n\r\t\u0041\u00e9\u20ac\ud83d\ude00")", error);
  ASSERT_TRUE(value) << error;
  EXPECT_EQ(value->text(), "\"\\/\b\f\n\r\tA\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80");
  // A surrogate without its other half is no character: it reads as U+FFFD.
  EXPECT_EQ(parse_json(R"("\ud800")", error)->text(), "\xef\xbf\xbd");
  EXPECT_EQ(parse_json(R"("\udc00x")", error)->text(), "\xef\xbf\xbdx");
  EXPECT_EQ(parse_json(R"("\ud800\u0041")", error)->text(),
            "\xef\xbf\xbd"
            "A");
  EXPECT_EQ(parse_json("\"\xc3\xa9\"", error)->text(), "\xc3\xa9");
}

TEST(Json, RefusesWhatIsNotJson) {
  for (const std::string_view text : {"",       "  ",    "{",     "}",       "[1,]",      "[,1]",        "{\"a\":1,}", "{\"a\"}", "{\"a\" 1}", "{1:2}", "01",
                                      "1.",     ".5",    "-",     "1e",      "1e+",       "+1",          "0x10",       "NaN",     "Infinity",  "tru",   "nul",
                                      "falsey", "[1] 2", "\"abc", "\"\\x\"", "\"\\u12\"", "\"\\u12g4\"", "'a'",        "[1 2]",   "\"a\nb\"",  "\"\t\""}) {
    std::string error;
    EXPECT_FALSE(parse_json(text, error)) << text;
    EXPECT_FALSE(error.empty()) << text;
  }
  std::string error;
  EXPECT_FALSE(parse_json(std::string_view("\"\0\"", 3), error));
  EXPECT_FALSE(parse_json(std::string_view("1\0", 2), error));
}

TEST(Json, NestingIsBounded) {
  const auto nested = [](std::size_t depth) { return std::string(depth, '[') + std::string(depth, ']'); };
  std::string error;
  EXPECT_TRUE(parse_json(nested(max_json_depth), error)) << error;
  EXPECT_FALSE(parse_json(nested(max_json_depth + 1), error));
  EXPECT_FALSE(parse_json(std::string(100000, '['), error));
  std::string objects;
  for (std::size_t i = 0; i <= max_json_depth; ++i) objects += "{\"a\":";
  objects += "1" + std::string(max_json_depth + 1, '}');
  EXPECT_FALSE(parse_json(objects, error));
}

// The writer's output is one line of valid UTF-8 JSON, whatever bytes a string holds.
TEST(Json, WritesValidUtf8OnOneLine) {
  Json j = Json::object();
  j.set("text", Json::string(std::string("a\"b\\c\nd\re\tf\x01g\x1f\x7f/", 16)));
  EXPECT_EQ(write_json(j), "{\"text\":\"a\\\"b\\\\c\\nd\\re\\tf\\u0001g\\u001f\x7f/\"}");
  const std::string fffd = "\xef\xbf\xbd";
  EXPECT_EQ(write_json(Json::string("\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80")), "\"\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80\"");
  EXPECT_EQ(write_json(Json::string("\xff")), "\"" + fffd + "\"");
  EXPECT_EQ(write_json(Json::string("\xc3")), "\"" + fffd + "\"");                                   // cut short
  EXPECT_EQ(write_json(Json::string("\xc3x")), "\"" + fffd + "x\"");                                 // cut short before a character
  EXPECT_EQ(write_json(Json::string("\xc0\xaf")), "\"" + fffd + fffd + "\"");                        // overlong
  EXPECT_EQ(write_json(Json::string("\xe0\x80\xaf")), "\"" + fffd + fffd + fffd + "\"");             // overlong
  EXPECT_EQ(write_json(Json::string("\xed\xa0\x80")), "\"" + fffd + fffd + fffd + "\"");             // a surrogate
  EXPECT_EQ(write_json(Json::string("\xf4\x90\x80\x80")), "\"" + fffd + fffd + fffd + fffd + "\"");  // past U+10FFFF
  EXPECT_EQ(write_json(Json::string(std::string("\0", 1))), "\"\\u0000\"");
  Json list = Json::array();
  list.push(Json::number(-7)).push(Json::boolean(true)).push(Json()).push(Json::object({{"k", Json::string("v")}}));
  EXPECT_EQ(write_json(list), "[-7,true,null,{\"k\":\"v\"}]");
  EXPECT_EQ(again(write_json(Json::string("\xff\n\xc3\xa9"))), "\"" + fffd + "\\n\xc3\xa9\"");
}

TEST(Json, ReadsIntegersAndMembers) {
  std::string error;
  const auto value = parse_json(R"({"n":42,"m":-7,"f":1.5,"e":1e3,"big":99999999999999999999,"s":"5","a":1,"a":2})", error);
  ASSERT_TRUE(value) << error;
  EXPECT_EQ(value->find("n")->as_integer(), 42);
  EXPECT_EQ(value->find("m")->as_integer(), -7);
  EXPECT_EQ(value->find("f")->as_integer(), std::nullopt);
  EXPECT_EQ(value->find("e")->as_integer(), std::nullopt);
  EXPECT_EQ(value->find("big")->as_integer(), std::nullopt);
  EXPECT_EQ(value->find("s")->as_integer(), std::nullopt);
  EXPECT_EQ(value->find("a")->as_integer(), 2);
  EXPECT_EQ(value->find("none"), nullptr);
  Json j = Json::object();
  j.set("x", Json::number(1)).set("y", Json::number(2)).set("x", Json::number(3));
  EXPECT_EQ(write_json(j), "{\"x\":3,\"y\":2}");
}

}  // namespace
}  // namespace argus::mcp
