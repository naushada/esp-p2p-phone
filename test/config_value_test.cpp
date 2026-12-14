#include <gtest/gtest.h>

#include "config/value.h"

using phone::config::Value;

namespace {
Value obj(std::initializer_list<std::pair<const char*, Value>> kv) {
  Value o = Value::makeObject();
  for (auto& [k, v] : kv) o.set(k, v);
  return o;
}
}  // namespace

TEST(ConfigValue, SetReplacesExistingKeyAndKeepsOrder) {
  Value o = Value::makeObject();
  o.set("a", Value::makeInt(1));
  o.set("b", Value::makeInt(2));
  o.set("a", Value::makeInt(3));
  ASSERT_EQ(o.keys().size(), 2U);
  EXPECT_EQ(o.keys()[0], "a");
  EXPECT_EQ(o.find("a")->asInt(), 3);
  EXPECT_EQ(o.find("missing"), nullptr);
}

TEST(ConfigValue, MergeIsDeepForObjectsAndReplacesEverythingElse) {
  Value list1 = Value::makeList();
  list1.push(Value::makeString("x"));
  list1.push(Value::makeString("y"));
  Value list2 = Value::makeList();
  list2.push(Value::makeString("z"));

  const Value base = obj({{"net", obj({{"a", Value::makeInt(1)}, {"b", Value::makeInt(2)}, {"l", list1}})},
                          {"keep", Value::makeBool(true)}});
  const Value over = obj({{"net", obj({{"b", Value::makeInt(20)}, {"l", list2}, {"c", Value::makeInt(3)}})}});

  const Value m = Value::merge(base, over);
  const Value* net = m.find("net");
  ASSERT_NE(net, nullptr);
  EXPECT_EQ(net->find("a")->asInt(), 1);
  EXPECT_EQ(net->find("b")->asInt(), 20);
  EXPECT_EQ(net->find("c")->asInt(), 3);
  ASSERT_EQ(net->find("l")->items().size(), 1U);  // replaced, not appended
  EXPECT_EQ(net->find("l")->items()[0].asString(), "z");
  EXPECT_TRUE(m.find("keep")->asBool());
}

TEST(ConfigValue, MergeScalarOverObjectReplaces) {
  const Value m = Value::merge(obj({{"a", obj({{"x", Value::makeInt(1)}})}}), obj({{"a", Value::makeInt(5)}}));
  EXPECT_EQ(m.find("a")->asInt(), 5);
}

TEST(ConfigValue, EqualityComparesStructure) {
  EXPECT_EQ(obj({{"a", Value::makeInt(1)}}), obj({{"a", Value::makeInt(1)}}));
  EXPECT_NE(obj({{"a", Value::makeInt(1)}}), obj({{"a", Value::makeInt(2)}}));
}
