#include <gtest/gtest.h>

#include "hal/fakes/fake_secret_store.h"
#include "system/identity.h"

using namespace phone;

namespace {
hal::MacAddress mac() { return *hal::MacAddress::parse("02:00:00:a1:b2:c3"); }
}  // namespace

TEST(UnitName, Validity) {
  for (const char* ok : {"kitchen", "hall-2", "A", "phone1", "a-b-c", "123", "abcdefghijklmnopqrstuvwx"}) {
    EXPECT_TRUE(sys::isValidUnitName(ok)) << ok;
  }
  for (const char* bad : {"", "-x", "has space", "a@b", "dot.name", "under_score", "abcdefghijklmnopqrstuvwxy", "caf\xc3\xa9"}) {
    EXPECT_FALSE(sys::isValidUnitName(bad)) << bad;
  }
}

TEST(UnitName, DefaultComesFromTheLastThreeMacBytes) {
  EXPECT_EQ(sys::defaultUserName(mac()), "phone-a1b2c3");
  EXPECT_EQ(sys::defaultUserName(*hal::MacAddress::parse("aa:bb:cc:00:0a:0b")), "phone-000a0b");
}

TEST(EffectiveUser, DefaultIsTheMacName) {
  hal::FakeSecretStore store;
  config::Config c;
  EXPECT_EQ(sys::effectiveUserName(c, store, mac()), "phone-a1b2c3");
}

TEST(EffectiveUser, ConfigBeatsTheDefaultAndTheStoredNameBeatsConfig) {
  hal::FakeSecretStore store;
  config::Config c;
  c.sip.user = "from-config";
  EXPECT_EQ(sys::effectiveUserName(c, store, mac()), "from-config");
  store.set(hal::kSecretUnitName, "kitchen");
  EXPECT_EQ(sys::effectiveUserName(c, store, mac()), "kitchen");
}

TEST(EffectiveUser, AnInvalidStoredNameIsIgnored) {
  hal::FakeSecretStore store;
  store.set(hal::kSecretUnitName, "not valid!");
  config::Config c;
  EXPECT_EQ(sys::effectiveUserName(c, store, mac()), "phone-a1b2c3");
}

TEST(EffectiveUser, TwoUnitsNeverCollideByDefault) {
  hal::FakeSecretStore store;
  config::Config c;
  EXPECT_NE(sys::effectiveUserName(c, store, mac()),
            sys::effectiveUserName(c, store, *hal::MacAddress::parse("02:00:00:a1:b2:c4")));
}
