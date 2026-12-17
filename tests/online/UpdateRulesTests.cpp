// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation (issue #525): what the updater decides from a version, a download address and
// release.json (update/UpdateRules.h). 2026.11.016 went out as "2026.11.016-51b37d2-dirty", and such a build never
// updates itself.

#include <gtest/gtest.h>

#include <string>

#include "update/UpdateRules.h"
#include "online/Json.h"

namespace
{
  const std::string kSha(64, 'A');
  const std::string kShaLower(64, 'a');

  scfa::online::JsonNode Json(
    const std::string& text
  )
  {
    const auto node = scfa::online::ParseJson(text);
    EXPECT_TRUE(node.has_value()) << text;
    return node ? *node : scfa::online::JsonNode{};
  }
} // namespace

TEST(
  UpdateRules,
  OnlyAReleasesOwnBuildUpdatesItself
)
{
  for (const char* const version : {"2026.11.016", "2026.11.016-nightly", "2026.12.001", "2026.11.1000"}) {
    EXPECT_TRUE(moho::IsReleaseVersion(version)) << version;
  }
  for (const char* const version :
       {"",
        "unknown",
        "51b37d2",
        "51b37d2-dirty",
        "2026.11.016-51b37d2",
        "2026.11.016-51b37d2-dirty", // what 016's exes report
        "2026.11.016-dirty",
        "2026.11.016-nightly-dirty",
        "2026.11.16",
        "2026.11.",
        "2026.11.016 ",
        " 2026.11.016",
        "v1.1.2",
        "2026.05.11.001-nightly",
        "2026.11.016-nightly-nightly",
        "-nightly"}) {
    EXPECT_FALSE(moho::IsReleaseVersion(version)) << version;
  }
}

TEST(
  UpdateRules,
  ReleasesAreOrderedAsTheyCameOut
)
{
  const char* const order[] = {
    "2025.12.030", "2026.01.001", "2026.11.016-nightly", "2026.11.016", "2026.11.999", "2026.11.1000", "2026.12.001"
  };
  for (std::size_t a = 0; a < std::size(order); ++a) {
    for (std::size_t b = 0; b < std::size(order); ++b) {
      EXPECT_EQ(moho::IsOlderRelease(order[a], order[b]), a < b) << order[a] << " before " << order[b];
    }
  }
}

TEST(
  UpdateRules,
  AStagedReleaseGoesOnceItIsOfNoUse
)
{
  EXPECT_TRUE(moho::IsStaleStage("2026.11.016", "2026.11.016"));
  EXPECT_TRUE(moho::IsStaleStage("2026.11.015", "2026.11.016"));
  EXPECT_TRUE(moho::IsStaleStage("2026.11.016-nightly", "2026.11.016"));
  EXPECT_FALSE(moho::IsStaleStage("2026.11.017", "2026.11.016"));
  EXPECT_FALSE(moho::IsStaleStage("2026.11.1000", "2026.11.999"));
  // A nightly takes the release of its own number, so the download stays.
  EXPECT_FALSE(moho::IsStaleStage("2026.11.016", "2026.11.016-nightly"));
  // Not a release's folder, or not a release's build: left alone.
  EXPECT_FALSE(moho::IsStaleStage("result", "2026.11.016"));
  EXPECT_FALSE(moho::IsStaleStage("2026.11.015", "2026.11.016-51b37d2-dirty"));
}

TEST(
  UpdateRules,
  FilesComeFromThisProjectsReleasesOnly
)
{
  const std::string good = "https://github.com/Draiget/scfa-re/releases/download/2026.11.016/release.json";
  EXPECT_TRUE(moho::AllowedReleaseUrl(good));
  for (const char* const url :
       {"",
        "http://github.com/Draiget/scfa-re/releases/download/2026.11.016/release.json",
        "https://github.com/Other/scfa-re/releases/download/2026.11.016/release.json",
        "https://github.com.example.com/Draiget/scfa-re/releases/download/x",
        "https://github.com/Draiget/scfa-re/releases/download/../../../Other/x/releases/download/a.zip",
        "http://127.0.0.1:8080/a.zip",
        "https://example.com/?https://github.com/Draiget/scfa-re/releases/download/x"}) {
    EXPECT_FALSE(moho::AllowedReleaseUrl(url)) << url;
  }
}

TEST(
  UpdateRules,
  ReleaseJsonNamesTheFileForASystem
)
{
  const auto manifest = Json(
    R"({"files": {"a.zip": {"package": "windows-x64", "sha256": ")" + kSha +
    R"("}, "b.zip": {"package": "windows-x86", "sha256": "short"}, "setup.exe": {"setup": "windows", "sha256": ")" +
    kShaLower + R"("}}})"
  );
  const auto package = moho::ManifestFile(manifest, "package", "windows-x64");
  ASSERT_TRUE(package.has_value());
  EXPECT_EQ(package->first, "a.zip");
  EXPECT_EQ(package->second, kShaLower);
  EXPECT_TRUE(moho::ManifestFile(manifest, "setup", "windows").has_value());
  EXPECT_FALSE(moho::ManifestFile(manifest, "package", "windows-x86").has_value()); // no whole SHA-256
  EXPECT_FALSE(moho::ManifestFile(manifest, "package", "linux-x64").has_value());
  EXPECT_FALSE(moho::ManifestFile(Json("{}"), "package", "windows-x64").has_value());
  EXPECT_FALSE(moho::ManifestFile(Json(R"({"files": []})"), "package", "windows-x64").has_value());
}

TEST(
  UpdateRules,
  OnlyTheRefusedLauncherIsRefused
)
{
  EXPECT_TRUE(moho::IsRefusedLauncher(R"(C:\Program Files\x\faforever-rust-client.exe)", ""));
  EXPECT_TRUE(moho::IsRefusedLauncher("/usr/bin/faforever-rust-client", ""));
  EXPECT_TRUE(moho::IsRefusedLauncher("C:/x/FAFOREVER-RUST-CLIENT.EXE", ""));
  EXPECT_TRUE(moho::IsRefusedLauncher(R"(C:\x\renamed.exe)", "FAForever Client"));
  // The official FAF client, other launchers, shells and Wine itself are not refused.
  EXPECT_FALSE(moho::IsRefusedLauncher(R"(C:\Program Files\FAF Client\faf-client.exe)", "FAF Client"));
  EXPECT_FALSE(moho::IsRefusedLauncher(R"(C:\Program Files\Java\bin\javaw.exe)", "Java(TM) Platform SE 21"));
  EXPECT_FALSE(moho::IsRefusedLauncher(R"(C:\Windows\System32\cmd.exe)", "Microsoft Windows Operating System"));
  EXPECT_FALSE(moho::IsRefusedLauncher("/usr/bin/wine64-preloader", ""));
  EXPECT_FALSE(moho::IsRefusedLauncher("faforever-rust-client-helper", ""));
  EXPECT_FALSE(moho::IsRefusedLauncher("", ""));
}

TEST(
  UpdateRules,
  ReleaseJsonListsThisExe
)
{
  const std::string b(64, 'b');
  const std::string c(64, 'c');
  const std::string d(64, 'd');
  const std::string manifest = R"({"schema": 1, "tag": "2026.12.003", "files": {"main_x64.exe": {"sha256": ")" + kSha +
    R"("}, "main.exe": {"sha256": ")" + b + R"("}, "scfa-engine-2026.12.003-x64.zip": {"package": "windows-x64", )" +
    R"("sha256": ")" + c + R"("}, "scfa-re-setup.exe": {"setup": "windows", "sha256": ")" + d + R"("}}})";
  const auto x64 = moho::ReleaseListsFile(manifest, kShaLower);
  ASSERT_TRUE(x64.has_value()) << x64.error();
  EXPECT_EQ(*x64, "2026.12.003");
  EXPECT_TRUE(moho::ReleaseListsFile(manifest, kSha).has_value());
  EXPECT_TRUE(moho::ReleaseListsFile(manifest, b).has_value());
  EXPECT_FALSE(moho::ReleaseListsFile(manifest, std::string(64, 'e')).has_value()); // not in the release
  EXPECT_FALSE(moho::ReleaseListsFile(manifest, c).has_value());                    // a package isn't an exe
  EXPECT_FALSE(moho::ReleaseListsFile(manifest, d).has_value());                    // nor is the setup
  EXPECT_FALSE(moho::ReleaseListsFile(manifest, "").has_value());                   // an exe that can't be read
  EXPECT_FALSE(moho::ReleaseListsFile(R"({"schema": 2, "tag": "x", "files": {}})", kSha).has_value());
  EXPECT_FALSE(moho::ReleaseListsFile("not json", kSha).has_value());
}

TEST(
  UpdateRules,
  ALauncherHandsTheGameOverOnlyToASignedRelease
)
{
  moho::OutsideLaunchFacts facts;
  // Started from its own shortcut: nothing to refuse, release or not.
  EXPECT_FALSE(moho::OutsideLaunchRefusal(facts).has_value());

  facts.handoff = true;
  facts.release = std::unexpected(std::string("there is no signed release.json next to it"));
  const auto unsigned_ = moho::OutsideLaunchRefusal(facts);
  ASSERT_TRUE(unsigned_.has_value());
  EXPECT_NE(unsigned_->find("there is no signed release.json next to it"), std::string::npos);
  facts.release = std::string("2026.12.003");
  EXPECT_FALSE(moho::OutsideLaunchRefusal(facts).has_value());

  // The test rigs' builds take the handoff without the release's conditions.
  moho::OutsideLaunchFacts rig;
  rig.handoff = true;
  rig.testBuild = true;
  EXPECT_FALSE(moho::OutsideLaunchRefusal(rig).has_value());

  // A handoff and GPGNet together: refused, signed release and test build alike.
  for (moho::OutsideLaunchFacts both : {facts, rig}) {
    both.gpgnet = true;
    const auto refusal = moho::OutsideLaunchRefusal(both);
    ASSERT_TRUE(refusal.has_value());
    EXPECT_NE(refusal->find("/scfahandoff"), std::string::npos);
  }

  // No return to a match by a handoff, in any build; a /rejoin without one (the game's own restart) stays.
  for (moho::OutsideLaunchFacts back : {facts, rig}) {
    back.rejoin = true;
    const auto refusal = moho::OutsideLaunchRefusal(back);
    ASSERT_TRUE(refusal.has_value());
    EXPECT_NE(refusal->find("/rejoin"), std::string::npos);
  }
  moho::OutsideLaunchFacts restart;
  restart.rejoin = true;
  EXPECT_FALSE(moho::OutsideLaunchRefusal(restart).has_value());

  // The refused launcher is refused whatever it asks for, in any build.
  for (moho::OutsideLaunchFacts refused : {moho::OutsideLaunchFacts{}, facts, rig}) {
    refused.refusedLauncher = "faforever-rust-client.exe";
    const auto refusal = moho::OutsideLaunchRefusal(refused);
    ASSERT_TRUE(refusal.has_value());
    EXPECT_NE(refusal->find("faforever-rust-client.exe"), std::string::npos);
  }
}

TEST(
  UpdateRules,
  TheLegacyGpgNetLaunchIsTakenForAnyFeaturedModFromAnyBuild
)
{
  // A plain build (no signed release.json, not a rig build) started over GPGNet for any featured mod: taken.
  moho::OutsideLaunchFacts legacy;
  legacy.gpgnet = true;
  legacy.release = std::unexpected(std::string("there is no signed release.json next to it"));
  EXPECT_FALSE(moho::OutsideLaunchRefusal(legacy).has_value());

  moho::OutsideLaunchFacts signedRelease = legacy;
  signedRelease.release = std::string("2026.12.004");
  EXPECT_FALSE(moho::OutsideLaunchRefusal(signedRelease).has_value());

  moho::OutsideLaunchFacts rig = legacy;
  rig.testBuild = true;
  EXPECT_FALSE(moho::OutsideLaunchRefusal(rig).has_value());

  for (moho::OutsideLaunchFacts start : {legacy, signedRelease, rig}) {
    // Through the adapter only: not with the game's own network, nor a return to a match.
    moho::OutsideLaunchFacts native = start;
    native.nativeNet = true;
    const auto nativeRefusal = moho::OutsideLaunchRefusal(native);
    ASSERT_TRUE(nativeRefusal.has_value());
    EXPECT_NE(nativeRefusal->find("/nativenet"), std::string::npos);

    moho::OutsideLaunchFacts server = start;
    server.serverSession = true;
    const auto serverRefusal = moho::OutsideLaunchRefusal(server);
    ASSERT_TRUE(serverRefusal.has_value());
    EXPECT_NE(serverRefusal->find("/connectserver"), std::string::npos);

    moho::OutsideLaunchFacts back = start;
    back.rejoin = true;
    const auto rejoinRefusal = moho::OutsideLaunchRefusal(back);
    ASSERT_TRUE(rejoinRefusal.has_value());
    EXPECT_NE(rejoinRefusal->find("/rejoin"), std::string::npos);

    // The refused launcher stays refused.
    moho::OutsideLaunchFacts refused = start;
    refused.refusedLauncher = "faforever-rust-client.exe";
    const auto launcherRefusal = moho::OutsideLaunchRefusal(refused);
    ASSERT_TRUE(launcherRefusal.has_value());
    EXPECT_NE(launcherRefusal->find("faforever-rust-client.exe"), std::string::npos);
  }
}
