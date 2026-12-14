#include <gtest/gtest.h>

#include <string>

#include "config/lua_loader.h"

using namespace phone::config;

namespace {
LuaResult run(const std::string& src, const LuaLimits& limits = {}) { return evaluateConfigChunk(src, "t.lua", limits); }
std::string failure(const std::string& src, const LuaLimits& limits = {}) {
  const auto r = run(src, limits);
  EXPECT_FALSE(r.value) << "expected failure for: " << src;
  return r.error;
}
}  // namespace

TEST(LuaLoader, ConvertsScalarsListsAndNestedTables) {
  const auto r = run(R"(return { a = 1, b = 2.5, c = "s", d = true, e = { 10, 20 }, f = { g = { h = 7 } }, z = {} })");
  ASSERT_TRUE(r.value) << r.error;
  const Value& v = *r.value;
  EXPECT_EQ(v.find("a")->kind(), Value::Kind::Int);
  EXPECT_EQ(v.find("a")->asInt(), 1);
  EXPECT_EQ(v.find("b")->kind(), Value::Kind::Double);
  EXPECT_DOUBLE_EQ(v.find("b")->asDouble(), 2.5);
  EXPECT_EQ(v.find("c")->asString(), "s");
  EXPECT_TRUE(v.find("d")->asBool());
  ASSERT_EQ(v.find("e")->kind(), Value::Kind::List);
  EXPECT_EQ(v.find("e")->items()[1].asInt(), 20);
  EXPECT_EQ(v.find("f")->find("g")->find("h")->asInt(), 7);
  EXPECT_EQ(v.find("z")->kind(), Value::Kind::Object);  // empty table
}

TEST(LuaLoader, AllowsComputationAndSafeLibraries) {
  const auto r = run(R"(
    local base = 3000
    return {
      ms = base * 2,
      s = string.format("%s-%d", "unit", 7),
      t = table.concat({ "a", "b" }, ","),
      m = math.max(1, 5),
      u = utf8.char(65),
    })");
  ASSERT_TRUE(r.value) << r.error;
  EXPECT_EQ(r.value->find("ms")->asInt(), 6000);
  EXPECT_EQ(r.value->find("s")->asString(), "unit-7");
  EXPECT_EQ(r.value->find("t")->asString(), "a,b");
  EXPECT_EQ(r.value->find("m")->asInt(), 5);
  EXPECT_EQ(r.value->find("u")->asString(), "A");
}

TEST(LuaLoader, KeepsEmbeddedZeroBytesInStrings) {
  const auto r = run("return { s = 'a\\0b' }");
  ASSERT_TRUE(r.value) << r.error;
  EXPECT_EQ(r.value->find("s")->asString(), std::string("a\0b", 3));
}

TEST(LuaLoader, ReportsSyntaxAndRuntimeErrorsWithChunkName) {
  EXPECT_NE(failure("return {").find("t.lua"), std::string::npos);
  EXPECT_NE(failure("error('boom')").find("boom"), std::string::npos);
  EXPECT_FALSE(failure("local x = nil; return x.y").empty());
}

TEST(LuaLoader, MustReturnATable) {
  EXPECT_NE(failure("return 5").find("must return a table"), std::string::npos);
  EXPECT_NE(failure("local x = 1").find("must return a table"), std::string::npos);
  EXPECT_NE(failure("return 'str'").find("must return a table"), std::string::npos);
}

TEST(LuaLoader, RejectsUnsupportedValuesAndKeys) {
  EXPECT_NE(failure("return { f = function() end }").find("unsupported value type 'function'"), std::string::npos);
  EXPECT_NE(failure("return { a = { b = string.len } }").find("a.b"), std::string::npos);
  EXPECT_NE(failure("return { [true] = 1 }").find("keys must be"), std::string::npos);
  EXPECT_NE(failure("return { [1.5] = 1 }").find("keys must be"), std::string::npos);
  EXPECT_NE(failure("return { a = 0/0 }").find("not finite"), std::string::npos);
  EXPECT_NE(failure("return { a = math.huge }").find("not finite"), std::string::npos);
}

TEST(LuaLoader, RejectsMixedAndGappedTables) {
  EXPECT_NE(failure("return { 1, 2, x = 3 }").find("mixes"), std::string::npos);
  EXPECT_NE(failure("return { [1] = 'a', [3] = 'c' }").find("1..n"), std::string::npos);
  EXPECT_NE(failure("return { [0] = 'a' }").find("1..n"), std::string::npos);
}

TEST(LuaLoader, RejectsCyclesAndDeepNesting) {
  EXPECT_NE(failure("local t = {}; t.self = t; return t").find("deeply"), std::string::npos);
  LuaLimits l;
  l.maxDepth = 2;
  EXPECT_TRUE(run("return { a = { b = 1 } }", l).value);
  EXPECT_NE(failure("return { a = { b = { c = 1 } } }", l).find("deeply"), std::string::npos);
}

TEST(LuaLoader, LimitsEntries) {
  LuaLimits l;
  l.maxEntries = 3;
  EXPECT_TRUE(run("return { 1, 2, 3 }", l).value);
  EXPECT_NE(failure("return { 1, 2, 3, 4 }", l).find("too many"), std::string::npos);
}

TEST(LuaLoader, StopsInfiniteLoops) {
  LuaLimits l;
  l.maxInstructions = 100000;
  EXPECT_NE(failure("while true do end", l).find("instruction limit"), std::string::npos);
  EXPECT_NE(failure("local n = 0; repeat n = n + 1 until false", l).find("instruction limit"), std::string::npos);
}

TEST(LuaLoader, StopsMemoryBombs) {
  EXPECT_NE(failure("local s = string.rep('x', 100000000); return { s = s }").find("memory"), std::string::npos);
  EXPECT_NE(failure("local t = {}; for i = 1, 10000000 do t[i] = i end; return t").find("memory"), std::string::npos);
}

TEST(LuaLoader, RejectsOversizedSourceAndBytecode) {
  LuaLimits l;
  l.maxSourceBytes = 16;
  EXPECT_NE(failure("return { aaaa = 1111111 }", l).find("too large"), std::string::npos);
  EXPECT_NE(failure(std::string("\x1b") + "Lua....").find("binary"), std::string::npos);
}

TEST(LuaLoader, DangerousGlobalsAreAbsent) {
  for (const char* expr : {"os", "io", "package", "debug", "require", "dofile", "loadfile", "load", "print",
                           "collectgarbage", "coroutine"}) {
    const auto r = run(std::string("return { present = ") + expr + " ~= nil }");
    ASSERT_TRUE(r.value) << expr << ": " << r.error;
    EXPECT_FALSE(r.value->find("present")->asBool()) << expr;
  }
  for (const char* expr : {"string.find", "string.match", "string.gmatch", "string.gsub"}) {
    const auto r = run(std::string("return { present = ") + expr + " ~= nil }");
    ASSERT_TRUE(r.value) << expr;
    EXPECT_FALSE(r.value->find("present")->asBool()) << expr;
  }
}

TEST(LuaLoader, StringMethodsOnLiteralsDoNotReachRemovedFunctions) {
  EXPECT_FALSE(failure("return { a = ('abc'):find('b') }").empty());
}

TEST(LuaLoader, StatesAreIsolatedBetweenFiles) {
  ASSERT_TRUE(run("leak = 42; return {}").value);
  const auto r = run("return { seen = leak ~= nil }");
  ASSERT_TRUE(r.value);
  EXPECT_FALSE(r.value->find("seen")->asBool());
}

TEST(LuaLoader, EmptyAndCommentOnlySourcesAreErrorsNotCrashes) {
  EXPECT_FALSE(failure("").empty());
  EXPECT_FALSE(failure("-- nothing").empty());
}
