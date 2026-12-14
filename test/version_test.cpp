#include <gtest/gtest.h>
#include <algorithm>

#include "common/version.h"

TEST(Version, IsNotEmpty) { EXPECT_FALSE(phone::version().empty()); }

TEST(Version, IsSemver) {
  const auto v = phone::version();
  EXPECT_EQ(std::count(v.begin(), v.end(), '.'), 2);
}
