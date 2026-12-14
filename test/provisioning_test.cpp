#include <gtest/gtest.h>

#include "hal/fakes/fake_secret_store.h"
#include "system/secrets.h"

using namespace phone;
using phone::sys::handleProvisioningLine;

TEST(PskValidity, EightToSixtyThreePrintableCharacters) {
  EXPECT_TRUE(sys::isValidPsk("12345678"));
  EXPECT_TRUE(sys::isValidPsk(std::string(63, 'a')));
  EXPECT_TRUE(sys::isValidPsk("with spaces ok"));
  EXPECT_FALSE(sys::isValidPsk("short"));
  EXPECT_FALSE(sys::isValidPsk(std::string(64, 'a')));
  EXPECT_FALSE(sys::isValidPsk(std::string("tab\there-ok")));
  EXPECT_FALSE(sys::isValidPsk("non-ascii-\xc3\xa9-key"));
}

TEST(ApplySecrets, NothingStoredLeavesTheConfiguredKey) {
  hal::FakeSecretStore store;
  config::Config c;
  EXPECT_EQ(sys::applySecrets(c, store), sys::SecretOutcome::NoneStored);
  EXPECT_TRUE(config::usesFactoryPsk(c));
}

TEST(ApplySecrets, TheStoredKeyBeatsAKeyFromALuaFile) {
  hal::FakeSecretStore store;
  store.set(hal::kSecretPairPsk, "stored-pair-key-1");
  config::Config c;
  c.network.psk = "key-from-a-lua-file";
  EXPECT_EQ(sys::applySecrets(c, store), sys::SecretOutcome::Applied);
  EXPECT_EQ(c.network.psk, "stored-pair-key-1");
  EXPECT_FALSE(config::usesFactoryPsk(c));
}

TEST(ApplySecrets, AnInvalidStoredKeyIsIgnoredAndReported) {
  hal::FakeSecretStore store;
  store.set(hal::kSecretPairPsk, "bad");
  config::Config c;
  c.network.psk = "configured-key-1";
  EXPECT_EQ(sys::applySecrets(c, store), sys::SecretOutcome::StoredButInvalid);
  EXPECT_EQ(c.network.psk, "configured-key-1");
}

TEST(Provisioning, SetStoresTheKeyAndAsksForARestart) {
  hal::FakeSecretStore store;
  const auto r = handleProvisioningLine("P2P-PSK-SET Zq81-pair-specific-key\r\n", store);
  EXPECT_TRUE(r.handled);
  EXPECT_TRUE(r.restart);
  EXPECT_EQ(r.text, "P2P-PSK-OK set");
  EXPECT_EQ(store.get(hal::kSecretPairPsk), "Zq81-pair-specific-key");
}

TEST(Provisioning, NoReplyEverContainsTheKey) {
  hal::FakeSecretStore store;
  const std::string key = "very-secret-key-123";
  for (const auto& line : {"P2P-PSK-SET " + key, std::string("P2P-PSK-STATUS"), "P2P-PSK-SET x" + key.substr(0, 3),
                           std::string("P2P-PSK-CLEAR"), "P2P-PSK-BOGUS " + key}) {
    EXPECT_EQ(handleProvisioningLine(line, store).text.find(key), std::string::npos) << line;
  }
}

TEST(Provisioning, RejectsABadKeyWithoutChangingTheStore) {
  hal::FakeSecretStore store;
  store.set(hal::kSecretPairPsk, "old-good-key-1");
  for (const char* line : {"P2P-PSK-SET short", "P2P-PSK-SET ", "P2P-PSK-SET", "P2P-PSK-SET\tabcdefghij"}) {
    const auto r = handleProvisioningLine(line, store);
    EXPECT_TRUE(r.handled) << line;
    EXPECT_FALSE(r.restart) << line;
    EXPECT_EQ(r.text.rfind("P2P-PSK-ERR", 0), 0U) << line;
  }
  EXPECT_EQ(store.get(hal::kSecretPairPsk), "old-good-key-1");
}

TEST(Provisioning, StatusSaysSetOrUnsetAndClearRemoves) {
  hal::FakeSecretStore store;
  EXPECT_EQ(handleProvisioningLine("P2P-PSK-STATUS", store).text, "P2P-PSK-OK status unset");
  handleProvisioningLine("P2P-PSK-SET abcdefgh-12345", store);
  const auto status = handleProvisioningLine("P2P-PSK-STATUS", store);
  EXPECT_EQ(status.text, "P2P-PSK-OK status set");
  EXPECT_FALSE(status.restart);
  const auto cleared = handleProvisioningLine("P2P-PSK-CLEAR", store);
  EXPECT_EQ(cleared.text, "P2P-PSK-OK cleared");
  EXPECT_TRUE(cleared.restart);
  EXPECT_FALSE(store.get(hal::kSecretPairPsk));
}

TEST(Provisioning, StorageFailureIsReportedAndNoRestartRequested) {
  hal::FakeSecretStore store;
  store.failWrites = true;
  const auto r = handleProvisioningLine("P2P-PSK-SET abcdefgh-12345", store);
  EXPECT_EQ(r.text, "P2P-PSK-ERR storage");
  EXPECT_FALSE(r.restart);
}

TEST(Provisioning, OtherLinesAreNotHandled) {
  hal::FakeSecretStore store;
  EXPECT_FALSE(handleProvisioningLine("CALL sip:x@y", store).handled);
  EXPECT_FALSE(handleProvisioningLine("", store).handled);
  EXPECT_FALSE(handleProvisioningLine("P2P-PSKX", store).handled);
  EXPECT_TRUE(handleProvisioningLine("P2P-PSK-SETX abcdefgh", store).handled);  // our prefix, unknown command
  EXPECT_FALSE(store.get(hal::kSecretPairPsk));
}

TEST(ProvisioningName, SetStatusAndClear) {
  hal::FakeSecretStore store;
  EXPECT_EQ(handleProvisioningLine("P2P-NAME-STATUS", store).text, "P2P-NAME-OK status unset");
  const auto set = handleProvisioningLine("P2P-NAME-SET kitchen\r\n", store);
  EXPECT_TRUE(set.handled);
  EXPECT_TRUE(set.restart);
  EXPECT_EQ(set.text, "P2P-NAME-OK set");
  EXPECT_EQ(store.get(hal::kSecretUnitName), "kitchen");
  const auto status = handleProvisioningLine("P2P-NAME-STATUS", store);
  EXPECT_EQ(status.text, "P2P-NAME-OK status kitchen");  // not a secret: it is reported
  EXPECT_FALSE(status.restart);
  const auto cleared = handleProvisioningLine("P2P-NAME-CLEAR", store);
  EXPECT_EQ(cleared.text, "P2P-NAME-OK cleared");
  EXPECT_TRUE(cleared.restart);
  EXPECT_FALSE(store.get(hal::kSecretUnitName));
}

TEST(ProvisioningName, RejectsBadNamesAndKeepsTheOldOne) {
  hal::FakeSecretStore store;
  store.set(hal::kSecretUnitName, "hall");
  for (const char* line : {"P2P-NAME-SET", "P2P-NAME-SET ", "P2P-NAME-SET -lead", "P2P-NAME-SET has space",
                           "P2P-NAME-SET a@b", "P2P-NAME-SET dot.name", "P2P-NAME-SET abcdefghijklmnopqrstuvwxy"}) {
    const auto r = handleProvisioningLine(line, store);
    EXPECT_TRUE(r.handled) << line;
    EXPECT_FALSE(r.restart) << line;
    EXPECT_EQ(r.text.rfind("P2P-NAME-ERR", 0), 0U) << line;
  }
  EXPECT_EQ(store.get(hal::kSecretUnitName), "hall");
}

TEST(ProvisioningName, TheNameAndTheKeyAreIndependent) {
  hal::FakeSecretStore store;
  handleProvisioningLine("P2P-PSK-SET abcdefgh-12345", store);
  handleProvisioningLine("P2P-NAME-SET kitchen", store);
  handleProvisioningLine("P2P-NAME-CLEAR", store);
  EXPECT_EQ(store.get(hal::kSecretPairPsk), "abcdefgh-12345");
  EXPECT_EQ(handleProvisioningLine("P2P-NAME-BOGUS", store).text, "P2P-NAME-ERR unknown command");
}
