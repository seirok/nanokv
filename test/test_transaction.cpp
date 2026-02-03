#include "../include/logger/logger.h"
#include "../include/lsm/engine.h"
#include "../include/lsm/level_iterator.h"
#include "lsm/transaction.h"
#include <cstdlib>
#include <filesystem>
#include <gtest/gtest.h>
#include <string>
#include <unordered_map>

using namespace ::tiny_lsm;
class TrancTest : public ::testing::Test {
protected:
  void SetUp() override {
    // Create a temporary test directory
    test_dir = "test_lsm_data";
    if (std::filesystem::exists(test_dir)) {
      std::filesystem::remove_all(test_dir);
    }
    std::filesystem::create_directory(test_dir);
  }

  void TearDown() override {
    // Clean up test directory
    if (std::filesystem::exists(test_dir)) {
      std::filesystem::remove_all(test_dir);
    }
  }

  std::string test_dir;
};

TEST_F(TrancTest, READ_UNCOMMITTED_CHECK) {
  LSM lsm(test_dir);
  auto tranc1 = lsm.begin_tran(IsolationLevel::READ_UNCOMMITTED);
  auto tranc2 = lsm.begin_tran(IsolationLevel::READ_COMMITTED);
  tranc1->put("key", "value1");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");

  tranc2->put("key", "value2");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value2");

  tranc2->commit();
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value2");
  tranc1->commit();
};

TEST_F(TrancTest, READ_COMMITTED_CHECK) {
  LSM lsm(test_dir);
  auto tranc1 = lsm.begin_tran(IsolationLevel::READ_COMMITTED);
  auto tranc2 = lsm.begin_tran(IsolationLevel::READ_COMMITTED);
  tranc1->put("key", "value1");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");

  tranc2->put("key", "value2");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");

  tranc2->commit();
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value2");
  tranc1->commit();
};

TEST_F(TrancTest, REPEATABLE_READ_CHECK) {
  LSM lsm(test_dir);
  auto tranc1 = lsm.begin_tran(IsolationLevel::REPEATABLE_READ);
  auto tranc2 = lsm.begin_tran(IsolationLevel::READ_COMMITTED);
  tranc1->put("key", "value1");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");

  tranc2->put("key", "value2");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");

  tranc2->commit();
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");
  tranc1->commit();
}

TEST_F(TrancTest, REPEATABLE_READ_ROLLBACK_CHECK) {
  LSM lsm(test_dir);
  auto tranc1 = lsm.begin_tran(IsolationLevel::REPEATABLE_READ);
  auto tranc2 = lsm.begin_tran(IsolationLevel::READ_COMMITTED);
  tranc1->put("key", "value1");
  EXPECT_TRUE(tranc1->get("key").has_value());
  EXPECT_EQ(tranc1->get("key").value(), "value1");

  tranc2->put("key", "value2");
  tranc2->commit();

  bool success = tranc1->commit();
  EXPECT_FALSE(success);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  init_spdlog_file();
  return RUN_ALL_TESTS();
}