#include "src/platform/windows/display_helper_request_policy.h"

#include <gtest/gtest.h>

namespace policy = display_helper_integration::request_policy;

TEST(DisplayHelperRequestPolicy, VerifyOnlyExtendedTargetsNeverPrepareTopologyOrPrimary) {
  for (const auto layout : {policy::VirtualDisplayLayout::Extended, policy::VirtualDisplayLayout::ExtendedPrimary, policy::VirtualDisplayLayout::ExtendedIsolated, policy::VirtualDisplayLayout::ExtendedPrimaryIsolated}) {
    const auto result = policy::evaluate({
      .configuration_option = policy::ConfigurationOption::VerifyOnly,
      .layout = layout,
      .virtual_display = true,
      .target_device_id = "tablet",
      .topology_snapshot = {{"physical"}},
    });
    EXPECT_TRUE(result.dispatch);
    EXPECT_EQ(result.device_preparation, policy::DevicePreparation::VerifyOnly);
    EXPECT_TRUE(result.topology.empty());
  }
}

TEST(DisplayHelperRequestPolicy, ExplicitExclusiveAndAutomaticExtendedKeepTheirPolicies) {
  const auto exclusive = policy::evaluate({
    .configuration_option = policy::ConfigurationOption::VerifyOnly,
    .virtual_display = true,
    .target_device_id = "tablet",
  });
  EXPECT_EQ(exclusive.device_preparation, policy::DevicePreparation::EnsureOnlyDisplay);
  EXPECT_EQ(exclusive.topology, (std::vector<std::vector<std::string>> {{"tablet"}}));
  const auto extended = policy::evaluate({
    .configuration_option = policy::ConfigurationOption::EnsureActive,
    .layout = policy::VirtualDisplayLayout::Extended,
    .virtual_display = true,
    .target_device_id = "tablet",
    .topology_snapshot = {{"physical"}, {"peer"}},
  });
  EXPECT_EQ(extended.device_preparation, policy::DevicePreparation::EnsureActive);
  EXPECT_EQ(extended.topology, (std::vector<std::vector<std::string>> {{"physical"}, {"peer"}, {"tablet"}}));
}

TEST(DisplayHelperRequestPolicy, ExtendedMergeRetainsPeersAndRestoresMissingCloneMembers) {
  const auto merged = policy::merge_extended_topology(
    {{"PHYSICAL"}, {"peer"}}, {{"physical", "cloned"}, {"second"}}, "tablet"
  );
  EXPECT_EQ(merged, (std::vector<std::vector<std::string>> {{"PHYSICAL", "cloned"}, {"peer"}, {"second"}, {"tablet"}}));
  EXPECT_EQ(policy::merge_extended_topology(merged, {{"physical", "cloned"}, {"second"}}, "TABLET"), merged);
}

TEST(DisplayHelperRequestPolicy, ReturnedPhysicalOutputRequiresFreshSettingsBaseline) {
  const std::vector<std::vector<std::string>> baseline {{"PRIMARY"}};
  const std::vector<std::vector<std::string>> live {{"PRIMARY"}, {"SCEPTRE"}, {"PEER"}, {"VIRTUAL"}};
  EXPECT_TRUE(policy::physical_topology_extends_baseline(baseline, {{"primary"}, {"SCEPTRE"}}));
  EXPECT_TRUE(policy::physical_topology_extends_baseline(baseline, {{"primary", "SCEPTRE"}}));
  EXPECT_EQ(policy::merge_extended_topology(live, baseline, "virtual"), live);
  EXPECT_EQ(baseline, (std::vector<std::vector<std::string>> {{"PRIMARY"}}));
}

TEST(DisplayHelperRequestPolicy, PartialEmptyOrCaseOnlyPhysicalEnumerationKeepsSettingsBaseline) {
  const std::vector<std::vector<std::string>> baseline {{"PRIMARY", "CLONE"}, {"SECONDARY"}};
  EXPECT_FALSE(policy::physical_topology_extends_baseline(baseline, {}));
  EXPECT_FALSE(policy::physical_topology_extends_baseline(baseline, {{"primary"}, {"", "CLONE", "clone"}}));
  EXPECT_FALSE(policy::physical_topology_extends_baseline(baseline, {{"secondary"}}));
  EXPECT_TRUE(policy::physical_topology_extends_baseline(baseline, {{"NEW_A", "NEW_B", "new_a"}}));
}

// ARBS-H 0.3.4 (H034 G3, kept): a virtual display APPLY without a target id is never sent (it could land on a
// physical display); with the target it is sent, whatever mode the virtual display has now.
TEST(DisplayHelperRequestPolicy, H034VirtualDisplayWithoutTargetIsNeverDispatched) {
  for (const auto option : {policy::ConfigurationOption::EnsureActive, policy::ConfigurationOption::EnsureOnlyDisplay, policy::ConfigurationOption::VerifyOnly}) {
    const auto empty = policy::evaluate({
      .configuration_option = option,
      .layout = policy::VirtualDisplayLayout::Exclusive,
      .virtual_display = true,
      .target_device_id = "",
      .topology_snapshot = {{"physical"}},
    });
    EXPECT_FALSE(empty.dispatch);
    EXPECT_FALSE(empty.device_preparation.has_value());
    EXPECT_TRUE(empty.topology.empty());
    const auto bound = policy::evaluate({
      .configuration_option = option,
      .layout = policy::VirtualDisplayLayout::Exclusive,
      .virtual_display = true,
      .target_device_id = "{odin-device}",
      .topology_snapshot = {{"physical"}},
    });
    EXPECT_TRUE(bound.dispatch);
  }
}
