/**
 * @file tests/unit/test_version_compare.cpp
 * @brief Unit tests for Vibepollo's semver comparison rules.
 */

#include <gtest/gtest.h>

#include <src/version_compare.h>

// ARBS-H 0.3.0: an installed 0.2.2 sees the v0.3.0 release as newer (update check), 0.3.0 does not.
TEST(VersionCompareTest, ArbsH022SeesV030) {
  EXPECT_LT(version_compare::compare_semver("0.2.2", "v0.3.0"), 0);
  EXPECT_GT(version_compare::compare_semver("v0.3.0", "0.2.2"), 0);
  EXPECT_EQ(version_compare::compare_semver("0.3.0", "v0.3.0"), 0);
  EXPECT_LT(version_compare::compare_semver("0.2.10", "0.3.0"), 0);
}

// ARBS-H 0.3.1 (H031): an installed 0.3.0 sees the v0.3.1 release as newer, 0.3.1 does not.
TEST(VersionCompareTest, ArbsH030SeesV031) {
  EXPECT_LT(version_compare::compare_semver("0.3.0", "v0.3.1"), 0);
  EXPECT_GT(version_compare::compare_semver("v0.3.1", "0.3.0"), 0);
  EXPECT_EQ(version_compare::compare_semver("0.3.1", "v0.3.1"), 0);
}

// ARBS-H 0.3.2 (H032): an installed 0.3.1 sees the v0.3.2 release as newer, 0.3.2 does not.
TEST(VersionCompareTest, ArbsH031SeesV032) {
  EXPECT_LT(version_compare::compare_semver("0.3.1", "v0.3.2"), 0);
  EXPECT_GT(version_compare::compare_semver("v0.3.2", "0.3.1"), 0);
  EXPECT_EQ(version_compare::compare_semver("0.3.2", "v0.3.2"), 0);
}

// ARBS-H 0.3.3 (H033): an installed 0.3.2 sees the v0.3.3 release as newer, 0.3.3 does not.
TEST(VersionCompareTest, ArbsH032SeesV033) {
  EXPECT_LT(version_compare::compare_semver("0.3.2", "v0.3.3"), 0);
  EXPECT_GT(version_compare::compare_semver("v0.3.3", "0.3.2"), 0);
  EXPECT_EQ(version_compare::compare_semver("0.3.3", "v0.3.3"), 0);
}

// ARBS-H 0.3.4 (H034): an installed 0.3.3 sees the v0.3.4 release as newer, 0.3.4 does not.
TEST(VersionCompareTest, ArbsH033SeesV034) {
  EXPECT_LT(version_compare::compare_semver("0.3.3", "v0.3.4"), 0);
  EXPECT_GT(version_compare::compare_semver("v0.3.4", "0.3.3"), 0);
  EXPECT_EQ(version_compare::compare_semver("0.3.4", "v0.3.4"), 0);
}

// ARBS-H 0.3.5 (PAD1): an installed 0.3.4 sees the v0.3.5 release as newer, 0.3.5 does not.
TEST(VersionCompareTest, ArbsH034SeesV035) {
  EXPECT_LT(version_compare::compare_semver("0.3.4", "v0.3.5"), 0);
  EXPECT_GT(version_compare::compare_semver("v0.3.5", "0.3.4"), 0);
  EXPECT_EQ(version_compare::compare_semver("0.3.5", "v0.3.5"), 0);
}

TEST(VersionCompareTest, StableRespinsSortAbovePlainRelease) {
  EXPECT_LT(version_compare::compare_semver("1.14.14", "1.14.14-stable.1"), 0);
  EXPECT_GT(version_compare::compare_semver("1.14.14-stable.1", "1.14.14"), 0);
}

TEST(VersionCompareTest, VLessReleaseTagsRemainCompatibleWithLegacyPrefixedTags) {
  EXPECT_EQ(version_compare::compare_semver("v1.18.4", "1.18.4"), 0);
  EXPECT_LT(version_compare::compare_semver("v1.18.4", "1.18.4-stable.2"), 0);
  EXPECT_GT(version_compare::compare_semver("1.18.4-stable.2", "v1.18.4"), 0);
}

TEST(VersionCompareTest, NonReleaseTagsCannotThrowOrOutrankVersions) {
  EXPECT_NO_THROW(version_compare::parse_semver("canary"));
  EXPECT_NO_THROW(version_compare::parse_semver("amf-intra-refresh-experimental-7bb77154b"));
  EXPECT_NO_THROW(version_compare::parse_semver("999999999999999999999.0.0"));
  EXPECT_GT(version_compare::compare_semver("1.19.0-beta.3", "canary"), 0);
  EXPECT_GT(version_compare::compare_semver("1.19.0-beta.3", "amf-intra-refresh-experimental-7bb77154b"), 0);
  EXPECT_GT(version_compare::compare_semver("1.19.0-beta.3", "999999999999999999999.0.0"), 0);
}

TEST(VersionCompareTest, StandardPrereleasesStayBelowRelease) {
  EXPECT_LT(version_compare::compare_semver("1.14.14-alpha.1", "1.14.14"), 0);
  EXPECT_LT(version_compare::compare_semver("1.14.14-beta.1", "1.14.14"), 0);
  EXPECT_LT(version_compare::compare_semver("1.14.14-rc.1", "1.14.14"), 0);
}

TEST(VersionCompareTest, StableRespinsStillCompareWithinTheirChannel) {
  EXPECT_LT(version_compare::compare_semver("1.14.14-stable.1", "1.14.14-stable.2"), 0);
  EXPECT_GT(version_compare::compare_semver("1.14.14-stable.1", "1.14.14-rc.9"), 0);
  EXPECT_EQ(version_compare::compare_semver("1.14.14+build.1", "1.14.14+build.2"), 0);
}

TEST(VersionCompareTest, StableRespinsAreNotPrereleaseChannel) {
  EXPECT_FALSE(version_compare::is_prerelease_channel("1.15.4"));
  EXPECT_FALSE(version_compare::is_prerelease_channel("1.15.4-stable.3"));
  EXPECT_FALSE(version_compare::is_prerelease_channel("v1.15.4-Stable.3"));
  EXPECT_TRUE(version_compare::is_prerelease_channel("1.15.5-alpha.3"));
  EXPECT_TRUE(version_compare::is_prerelease_channel("1.15.5-beta.1"));
  EXPECT_TRUE(version_compare::is_prerelease_channel("1.15.5-rc.1"));
}
