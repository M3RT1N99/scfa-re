// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// Every version that something in the project is fetched, built or served with has one home: its row in
// cmake/settings/tools.cmake, or a file that Dependabot raises. These rules find each declaration of a version in the
// files that Git knows, and say which has no home, or two. A way to declare or to fetch something that nobody has named
// here is a breach too, so that a new one cannot come in unseen.
//
// Only the files of the change are looked at, and all of them on master and when the rows themselves change.
// https://github.com/Draiget/scfa-re/blob/master/docs/development/TOOLCHAINS.md#what-guards-it
#include "Versions.h"

#include <optional>

namespace
{
  using namespace rules;

  constexpr const char* kOneFile = ". See docs/rules/every-version-stands-in-one-file.md";

  // ---- The forms of a declaration ----

  constexpr const char* kLibraryRow =
    "Give it a row and read it from there with scfa_library_of (cmake/ScfaTools.cmake):\n"
    "    scfa_library(<name> RELEASE <version>\n"
    "      NEWEST github:<owner>/<name>\n"
    "      LICENSE \"<licence>\"\n"
    "      TEXT all <the file with it, below dependencies/>\n"
    "      FOR \"<what it does here>\"\n"
    "      URL <address, with <release> in place of the version>\n"
    "      SHA256 any <digest>)\n"
    "   ";
  constexpr const char* kToolRow = "Give it a row and read it from there with scfa_tool_of (cmake/ScfaTools.cmake):\n"
                                   "    scfa_tool(<system, or ALL> <name> RELEASE <version>\n"
                                   "      FREE|PROOF \"<how it may be raised>\"\n"
                                   "      NEWEST <where to ask>\n"
                                   "      SHA256 <platform> <digest>)\n"
                                   "   ";
  constexpr const char* kImageRow =
    "Give it a row, and write the same text here, which no other file can give to Docker:\n"
    "    scfa_image(<name> RELEASE <image>:<tag>@sha256:<digest>\n"
    "      NEWEST docker:<image>\n"
    "      FOR \"<what runs in it>\")\n"
    "   ";
  constexpr const char* kCode = R"((?!.*\.(md|cpp|h|hpp|inl|lua|hlsli?|java|js|ts)$).*)";

  /** A way to write a version down: how it is found in a line, where, and what to do in place of it. */
  struct Form
  {
    std::string name;
    std::regex files;
    std::vector<std::string> words; ///< a line has one of them. To look for a word is a hundred times quicker
    std::regex pattern;             ///< what it finds is its first group
    std::string todo;
    std::string file; ///< with `planted`, a line that it finds there
    std::string planted;
  };

  const std::vector<Form>& Forms()
  {
    static const std::vector<Form> forms{
      {"an image",
       std::regex(R"((.*/)?([^/]*Dockerfile[^/]*|[^/]*\.(ya?ml|tmpl)))"),
       {"FROM ", "image:", "container:", "--from="},
       std::regex(
         R"re((?:^\s*(?:- +)?(?:FROM +(?:--\S+ +)*|image: +|container: +)|[{,] *image: *|^\s*COPY .*--from=(?=\S*[:/])))re"
         R"re(["']?([a-z0-9][\w.-]*(?::\d+(?=/))?[\w./-]*(?::[\w.-]+)?(?:@sha256:[0-9a-f]+)?)["']?(?:[ ,}]|$))re"
       ),
       kImageRow,
       "tools/deploy/Dockerfile",
       "FROM golang:1.99 AS other"},
      {"an image",
       std::regex(R"(.*\.(sh|ps1|py|cmake|bat|cmd))"),
       {"ubuntu:", "debian:", "linux:", "alpine:", "fedora:", "suse/", "golang:", "python:", "node:", "redis:"},
       std::regex(
         R"re(^[^#]*?[\s("'=]((?:[a-z]+/)?(?:ubuntu|debian|almalinux|archlinux|rockylinux|alpine|fedora|opensuse/\w+|golang|python|node|redis):[a-z0-9][\w.-]*(?:@sha256:[0-9a-f]+)?)(?:[\s)"']|$))re"
       ),
       kImageRow,
       "tools/linux/toolchain.sh",
       "images=(debian:99)"},
      {"a package in a version, installed by hand",
       std::regex(".*"),
       {" install", " add ", "npm", "npx", "Install-Module", "sdkmanager"},
       std::regex(
         R"re((\b(?:pip3?|pipx|uv tool|uv pip) install\b.*[\w\]]==\d\S*)re"
         R"re(|\b(?:npm|pnpm|yarn|npx)\b.*[a-z]@\d\S*)re"
         R"re(|\b(?:apt|apt-get|dnf|yum|apk)\b.* (?:install|add)\b.*[a-z]=\d\S*)re"
         R"re(|\bbrew install\b.*[a-z]@\d\S*)re"
         R"re(|\b(?:choco|winget|gem|dotnet tool) install\b.*(?:--version|-v)[ =]\S*\d\S*)re"
         R"re(|\bInstall-Module\b.*Version +\S*\d\S*)re"
         R"re(|\bsdkmanager\b.*[;-]\d\S*)re"
         R"re(|\bgo install\b.*@v?\d\S*))re"
       ),
       kToolRow,
       "tools/release/linux/package.sh",
       "pip install wheel==1.2"},
      {"a version that CMake fetches",
       std::regex(R"((.*/)?(CMakeLists\.txt|.*\.cmake))"),
       {"GIT_TAG", "SVN_REVISION", "URL_HASH", "URL_MD5"},
       std::regex(R"re(\b((?:GIT_TAG|SVN_REVISION) +["']?(?!\$)[^\s"')]+|URL_(?:HASH|MD5) +["']?\w+=[0-9a-f]{8,}))re"),
       kLibraryRow,
       "cmake/ScfaPosix.cmake",
       "  GIT_TAG v1.2.3"},
      {"the number of an SDK or of a language",
       std::regex(R"((.*/)?(.*\.(gradle|kts|cmake|toml)|CMakeLists\.txt|go\.mod))"),
       {"Sdk",
        "ToolsVersion",
        "ndkVersion",
        "JavaVersion",
        "jvmToolchain",
        "API_LEVEL",
        "DEPLOYMENT_TARGET",
        "go ",
        "toolchain "},
       std::regex(
         R"re((\b(?:compileSdk|minSdk|targetSdk|compileSdkVersion|minSdkVersion|targetSdkVersion|buildToolsVersion|ndkVersion)\b *[=(]? *["']?\d\S*)re"
         R"re(|\bJavaVersion\.VERSION_\d+|\bjvmToolchain\(\d+|\w*(?:API_LEVEL|DEPLOYMENT_TARGET) +["']?\d\S*)re"
         R"re(|^(?:go|toolchain) (?:go)?\d\S*))re"
       ),
       kToolRow,
       "android/app/build.gradle.kts",
       "    minSdk = 99"},
      {"a plugin or a library of Gradle",
       std::regex(R"(.*\.(gradle|kts)|.*\.versions\.toml)"),
       {"id(", ":"},
       std::regex(R"re((\bid\("[^"]+"\) *version *"[^"]+"|"[\w.-]+:[\w.-]+:\d[^"]*"))re"),
       "Write it in a file of android/, which Dependabot raises",
       "tools/new/build.gradle.kts",
       "    implementation(\"a.b:c:1.2.3\")"},
    };
    return forms;
  }

  constexpr const char* kAddress = "a download in a version";
  constexpr const char* kDigest = "a digest";
  constexpr const char* kText = "a version in a text";
  constexpr const char* kManifest = "a list of versions of a new kind";
  constexpr const char* kFetch = "a new place that downloads";
  constexpr const char* kAdded = "an ADD of Docker without the digest of its address";

  // ---- What stands elsewhere ----

  /** Files whose declarations have another home than the rows, each with its reason. One that hides nothing has to go.
   */
  struct Elsewhere
  {
    std::string files;
    std::set<std::string> forms;
    std::string reason;
    std::string ecosystem; ///< that of Dependabot which raises them, or ""
    std::string text = ""; ///< the only one that it is for, or "" for each of these forms
  };

  const std::vector<Elsewhere>& Homes()
  {
    static const std::vector<Elsewhere> homes{
      {R"(android/.*\.gradle\.kts)", {"a plugin or a library of Gradle"}, "Dependabot raises them", "gradle"},
      {R"(android/gradle/wrapper/gradle-wrapper\.properties)", {kAddress, kDigest}, "Dependabot raises it", "gradle"},
      {R"(cmake/launch/(linters|replays)/requirements\.txt)", {kDigest}, "Dependabot raises it", "pip"},
      {R"(tools/dashboard/package-lock\.json)", {kAddress}, "Dependabot raises it", "npm"},
      {R"(tests/launch/VersionRules\.cpp)",
       {"a package in a version, installed by hand"},
       "the faults that this file plants",
       ""},
      {"tests/.*", {kAddress, kDigest}, "what a test gives to a parser or compares; nothing fetches it", ""},
      {R"(src/moho/app/MapGenerator\.cpp)", {kDigest}, "each release of the map generator that a replay may name", ""},
      {R"(data/fa-lua/manifest\.txt)",
       {kDigest},
       "what tools/fa-lua/refresh.py took from FAF's branches, file by file",
       ""},
      {R"(cmake/Scfa(PgoNames|FafUidKey)\.cmake)",
       {kDigest},
       "of bytes that are made or read here, not of a download",
       ""},
      {R"(android/README\.md|android/app/.*\.java)", {kDigest}, "the certificate that the app is signed with", ""},
      {R"(dependencies/patches/.*\.md)", {kText}, "measured with that release, which is a fact about it", ""},
      {R"(cmake/ScfaTools\.cmake)", {"an image"}, "words that its own check of a version has to refuse", ""},
      {R"(docs/rules/.*\.md)", {kAddress}, "the example of what is wrong", ""},
    };
    return homes;
  }

  /** The files that download something, each with what it does about versions. */
  struct Fetcher
  {
    std::string files;
    std::string reason;
  };

  const std::vector<Fetcher>& Fetchers()
  {
    static const std::vector<Fetcher> fetchers{
      {R"(cmake/ScfaDownloads\.cmake)", "every download of a build, compared with the digest of its row"},
      {R"(cmake/ScfaTool(Updates|Advisories)\.cmake)", "asks for the newest releases and for known vulnerabilities"},
      {R"(CMakeLists\.txt|tests/memory/LuaArenaTests\.cmake)", "FetchContent with address and digest of a row"},
      {R"(cmake/launch/commands/update\.cmake)", "the mods of the player, in the version that their author gives"},
      {R"(cmake/launch/with\.cmake|tests/launch/on-windows\.cmake)", "commits of the project itself"},
      {R"(tools/release/macos/build\.sh|\.github/workflows/nightly-release\.yml)", "commits of the project itself"},
      {R"(tools/linux/toolchain\.sh|\.github/actions/(android|windows)-build/get-\w+\.(sh|ps1))",
       "a tool by its row, compared with the digest there"},
      {R"(tools/netcompare/Dockerfile|android/map_java\.py)", "a library by its row, with its digest"},
      {R"(tools/(deploy/deploy-remote\.ps1|provision/cloud-init\.sh\.tmpl))", "asks a server of ours how it is"},
      {R"(cmake/ScfaNetwork\.cmake|scripts/perf/vault_scan\.py|tools/(replay-parity|server-shadow)/\w+\.py|\.github/workflows/parity-prewarm\.yml)",
       "replays and data of FAF, which people play and nobody builds with"},
      {R"(cmake/launch/systems/linux\.cmake|tools/ui-textures/render\.py)", "tells people what to install"},
    };
    return fetchers;
  }

  /** Lists of versions that a package manager reads, by the one of Dependabot that raises them. */
  struct Manifest
  {
    std::string files;
    std::string ecosystem;
  };

  const std::vector<Manifest>& Manifests()
  {
    static const std::vector<Manifest> manifests{
      {R"((.*/)?go\.mod)", "gomod"},
      {R"((.*/)?package\.json)", "npm"},
      {R"((.*/)?requirements[^/]*\.(txt|in))", "pip"},
      {R"((.*/)?(build|settings)\.gradle(\.kts)?)", "gradle"},
    };
    return manifests;
  }

  /** The files that other package managers read. None is here, so whoever brings the first one names its home. */
  constexpr const char* kStrangers =
    R"((.*/)?(vcpkg(-configuration)?\.json|conanfile\.(txt|py)|Pipfile(\.lock)?|pyproject\.toml|setup\.(py|cfg)|)"
    R"(poetry\.lock|uv\.lock|environment\.ya?ml|\.python-version|[^/]*\.(cs|vcx|fs)proj|packages\.config|global\.json|)"
    R"(Directory\.Packages\.props|Gemfile(\.lock)?|composer\.json|pom\.xml|[^/]*\.versions\.toml|flake\.(nix|lock)|)"
    R"(\.tool-versions|\.?mise\.toml|\.nvmrc|\.node-version|\.sdkmanrc|Brewfile|MODULE\.bazel|WORKSPACE|yarn\.lock|)"
    R"(pnpm-lock\.yaml|bun\.lockb?|deno\.jsonc?|Podfile|Package\.swift|Cargo\.(toml|lock)|rust-toolchain(\.toml)?|)"
    R"(go\.work|[^/]*\.wrap|)"
    R"(xmake\.lua|Chart\.yaml|devcontainer\.json|\.pre-commit-config\.yaml|Jenkinsfile|\.gitlab-ci\.yml|CPM[^/]*\.cmake))";

  // ---- Looking ----

  /** A declaration of a version. */
  struct Declaration
  {
    int line = 0;
    std::string form;
    std::string what;
    std::string row; ///< the one whose version a text repeats
  };
  using Declarations = std::vector<Declaration>;

  std::string Low(
    std::string text
  )
  {
    std::ranges::transform(text, text.begin(), [](const unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    return text;
  }

  /** What people call a row, in small letters, with its version.
   */
  struct Name
  {
    std::string name;
    std::string row;
    std::string version;
    bool ofSystem = false; ///< a row of one system, whose name has other versions too: SystemsIn looks for these
  };

  std::vector<Name> NamesOf(
    const Tools& tools
  )
  {
    // Where a text does not use the name of the row or of the project's repository.
    static const std::multimap<std::string, std::string> others{
      {"LIBRARY mbedtls", "mbed tls"},
      {"LIBRARY zstd", "zstandard"},
      {"LIBRARY xz", "xz utils"},
      {"LIBRARY dxc", "directx shader compiler"},
      {"LIBRARY exo2", "exo 2"},
      {"LIBRARY vulkan", "vulkan headers"},
      {"IMAGE go", "golang"},
      {"IMAGE otel-collector", "opentelemetry-collector"},
      {"IMAGE otel-collector", "opentelemetry-collector-contrib"},
      {"IMAGE otel-collector", "otelcol"},
    };
    // The rows of one system, by the words of a guide. The number of oldest-android is not the one that people say.
    static const std::multimap<std::string, std::string> systems{
      {"WINDOWS llvm", "llvm"},
      {"WINDOWS llvm", "clang"},
      {"WINDOWS llvm", "clang-cl"},
      {"WINDOWS runner", "windows"},
      {"LINUX llvm", "llvm"},
      {"LINUX llvm", "clang"},
      {"LINUX image", "ubuntu"},
      {"LINUX runner", "ubuntu"},
      {"LINUX glibc", "glibc"},
      {"LINUX oldest-glibc", "glibc"},
      {"ANDROID ndk", "ndk"},
      {"ANDROID sdk", "android sdk"},
      {"WINDOWS msvc", "msvc"},
      {"MACOS sdk", "macos sdk"},
      {"MACOS oldest-macos", "macos"},
      {"MACOS runner", "macos"},
      {"IMAGE go", "go"},
    };
    // Words that mean something else too: the interface Vulkan, any server and any Java.
    static const std::set<std::string> plain{"vulkan", "server", "map-java", "netlab-java", "dxsdk", "go"};
    static const std::regex project(R"((?:github|tags|commit):[\w.-]+/([\w.-]+).*)");
    std::vector<Name> names;
    for (const auto& [row, tool] : tools) {
      const std::size_t space = row.find(' ');
      const std::string kind = row.substr(0, space);
      const std::string own = Low(row.substr(space + 1));
      for (auto [at, end] = systems.equal_range(row); at != end; ++at) {
        const std::string release = Low(ValueOf(tools, row));
        const bool named = release.starts_with(at->second + "-"); // windows-2022
        names.push_back({at->second, row, named ? release.substr(at->second.size() + 1) : VersionIn(release), true});
      }
      if (kind != "LIBRARY" && kind != "IMAGE" && kind != "ALL") {
        continue;
      }
      std::set<std::string> all;
      if (!plain.contains(own)) {
        all.insert(own);
      }
      std::smatch found;
      const std::string newest = ValueOf(tools, row, "NEWEST");
      if (std::regex_match(newest, found, project) && !plain.contains(Low(found[1]))) {
        all.insert(Low(found[1]));
      }
      for (auto [at, end] = others.equal_range(row); at != end; ++at) {
        all.insert(at->second);
      }
      for (const std::string& name : all) {
        names.push_back({name, row, VersionIn(ValueOf(tools, row))});
      }
    }
    return names;
  }

  /** The name that stands before the version at `at`, over `v`, `release`, brackets and the address of a link. */
  const Name* NameBefore(
    const std::vector<Name>& names,
    const std::string_view line,
    std::size_t at
  )
  {
    const std::string before = Low(std::string(line.substr(at > 200 ? at - 200 : 0, at > 200 ? 200 : at)));
    std::string_view rest = before;
    static const std::vector<std::string_view> fill{"version", "release", "tag", "at", "commit", "v"};
    for (bool again = true; again;) {
      again = false;
      while (!rest.empty() && std::string_view(" \t`*_-:@/([=\"'").contains(rest.back())) {
        rest.remove_suffix(1);
      }
      if (const std::size_t link = rest.rfind("]("); rest.ends_with(')') && link != std::string_view::npos) {
        rest = rest.substr(0, link);
        again = true;
      }
      for (const std::string_view word : fill) {
        if (
          rest.ends_with(word) &&
          (rest.size() == word.size() ||
           std::isalnum(static_cast<unsigned char>(rest[rest.size() - word.size() - 1])) == 0)
        ) {
          rest.remove_suffix(word.size());
          again = true;
        }
      }
    }
    const Name* best = nullptr;
    for (const Name& name : names) {
      if (
        !name.ofSystem && rest.ends_with(name.name) &&
        (rest.size() == name.name.size() ||
         std::isalnum(static_cast<unsigned char>(rest[rest.size() - name.name.size() - 1])) == 0) &&
        (best == nullptr || name.name.size() > best->name.size())
      ) {
        best = &name;
      }
    }
    return best;
  }

  /** Whether `version`, found in a text, is the one of the row: a commit is often written with its first digits. */
  bool IsVersionOf(
    const std::string& version,
    const Name& name
  )
  {
    return version == name.version ||
      (name.version.size() == 40 && version.size() >= 8 && name.version.starts_with(version));
  }

  /** The rows of one system whose version a line of a guide says, whole or its first numbers: LLVM 18 of 18.1.8. */
  std::vector<std::pair<std::string, const Name*>> SystemsIn(
    const std::string_view line,
    const std::vector<Name>& names
  )
  {
    std::vector<std::pair<std::string, const Name*>> all;
    const std::string low = Low(std::string(line));
    const auto isWord = [&](std::size_t at) {
      return std::isalnum(static_cast<unsigned char>(low[at])) != 0;
    };
    for (const Name& name : names) {
      for (std::size_t at = name.ofSystem ? low.find(name.name) : std::string::npos; at != std::string::npos;
           at = low.find(name.name, at + 1)) {
        std::size_t begin = at + name.name.size();
        if ((at > 0 && isWord(at - 1)) || begin >= low.size() || !std::string_view(" -:").contains(low[begin])) {
          continue;
        }
        const std::size_t end = std::min(low.find_first_not_of("0123456789.", ++begin), low.size());
        std::string version = low.substr(begin, end - begin);
        while (version.ends_with('.')) {
          version.pop_back();
        }
        const bool isWhole = end == low.size() || !isWord(end);
        const auto isPartOf = [&](const std::string& whole) {
          return whole == version || whole.starts_with(version + ".");
        };
        if (!version.empty() && isWhole && isPartOf(name.version)) {
          all.emplace_back(version, &name);
        }
      }
    }
    return all;
  }

  /** What a Dockerfile fetches with ADD, each as its digest and address, and the names of its stages. An instruction
   * may go over several lines. */
  void AddedByDocker(
    const std::string& text,
    Declarations& all,
    std::set<std::string>& stages
  )
  {
    static const std::regex stage(R"re(^\s*FROM\s.*\sAS\s+(\S+)\s*$)re", std::regex::icase);
    static const std::regex added(R"re(^\s*ADD\s)re", std::regex::icase);
    static const std::regex checked(R"re(\s--checksum=sha256:([0-9a-f]{64})\s)re");
    static const std::regex address(R"re(\s["\[]*((?:https?|git|ssh)://[^\s"',\]]+|git@[^\s"',\]]+))re");
    std::string whole;
    int first = 0;
    for (const auto& [number, line] : Lines(text)) {
      first = whole.empty() ? number : first;
      whole += line;
      if (whole.ends_with('\\')) {
        whole.back() = ' ';
        continue;
      }
      std::smatch found;
      if (std::regex_match(whole, found, stage)) {
        stages.insert(found[1]);
      } else if (std::regex_search(whole, added)) {
        const std::string digest = std::regex_search(whole, found, checked) ? found.str(1) : "";
        for (std::sregex_iterator at(whole.begin(), whole.end(), address), end; at != end; ++at) {
          all.push_back({first, kAdded, digest + " " + at->str(1), ""});
        }
      }
      whole.clear();
    }
  }

  /** Each declaration in a file. The names are those of the rows. */
  Declarations LookAt(
    const std::string& file,
    const std::string& text,
    const std::vector<Name>& names
  )
  {
    // What tells of a day that is over names the versions of that day.
    static const std::regex past(R"((docs/(changelog|measurements)|\.plans)/.*|(.*/)?CHANGELOG[^/]*)");
    // Dependabot raises these lists, also where one names a tool that has a row of its own.
    static const std::regex packages(R"((.*/)?package(-lock)?\.json)");
    static const std::regex document(R"(.*\.(md|bat|cmd|ps1|command|html))");
    static const std::regex address(R"re(https?\\?://[^\s"'`<>)]*)re");
    static const std::regex download(
      R"(/releases/download/|/archive/|//codeload\.|//raw\.githubusercontent\.com|//(cdn|esm|unpkg|cdnjs)\.|\.(zip|tar|tgz|exe|msi|7z|dmg|jar|whl|deb|rpm|pkg|AppImage|nupkg)\b)"
    );
    const bool tells = std::regex_match(file, past) || std::regex_match(file, packages);
    const bool isDocument = std::regex_match(file, document);
    const auto hasOneOf = [](const std::string_view where, const auto& words) {
      return std::ranges::any_of(words, [&](const auto& word) {
        return where.contains(word);
      });
    };
    std::vector<const Form*> forms;
    for (const Form& form : Forms()) {
      if (std::regex_match(file, form.files) && hasOneOf(text, form.words)) {
        forms.push_back(&form);
      }
    }
    static const std::regex programs(kCode);
    static const std::regex strangers(kStrangers);
    static const std::regex fetches(
      R"((^|[\s;|&(@"])(curl|wget) .*(https?:|\$|-[oO])|\bInvoke-(WebRequest|RestMethod)\b|\bStart-BitsTransfer\b)"
      R"(|\bDownloadFile\(|\burlopen\(|\burlretrieve\(|\brequests\.get\(|\bfile\( *DOWNLOAD\b|\bFetchContent_Declare\b)"
      R"(|\bCPMAddPackage\b|\bgit (-\S+ \S+ )*clone\b|^ADD (--\S+ )*https?:|\bdocker pull \S|\bnpx \S|\bsnap install \S)"
      R"(|\bgh release download\b)"
    );
    static const std::vector<std::string_view> downloaders{
      "curl ",
      "wget ",
      "Invoke-",
      "BitsTransfer",
      "DownloadFile",
      "urlopen",
      "urlretrieve",
      "requests.get",
      "DOWNLOAD",
      "FetchContent",
      "CPMAdd",
      "clone",
      "ADD ",
      "docker pull",
      "npx ",
      "snap install",
      "gh release"
    };
    bool fetched = !std::regex_match(file, programs) || !hasOneOf(text, downloaders);
    Declarations all;
    if (std::regex_match(file, strangers)) {
      all.push_back({1, kManifest, file, ""});
    }
    std::set<std::string> stages; // of a Dockerfile, which a later FROM may name
    if (static const std::regex docker(R"((.*/)?[^/]*Dockerfile[^/]*)"); std::regex_match(file, docker)) {
      AddedByDocker(text, all, stages);
    }
    int number = 0;
    for (std::size_t at = 0; at < text.size();) {
      const std::size_t end = std::min(text.find('\n', at), text.size());
      const std::string_view line(text.data() + at, end - at);
      at = end + 1;
      ++number;
      if (!fetched && hasOneOf(line, downloaders)) {
        const std::string whole(line);
        const std::size_t first = whole.find_first_not_of(" \t");
        if (whole[first] != '#' && !whole.substr(first).starts_with("//") && std::regex_search(whole, fetches)) {
          fetched = true; // once for a file, which is known or not
          all.push_back({number, kFetch, whole.substr(first, 100), ""});
        }
      }
      const std::vector<VersionAt> versions = VersionsIn(line);
      if (line.size() > 20000) { // a picture in letters, or a table that a program wrote
        continue;
      }
      if (!tells) {
        std::set<std::string> said;
        for (const auto& [version, name] : SystemsIn(line, names)) {
          // A comment may tell a fact about LLVM 18, but the whole release is the one of the row.
          if (
            (isDocument || (version == name->version && std::ranges::count(version, '.') >= 2)) &&
            said.insert(name->name + " " + version).second
          ) {
            all.push_back({number, kText, name->name + " " + version, name->row});
          }
        }
      }
      std::string whole;
      for (const Form* const form : forms) {
        if (hasOneOf(line, form->words)) {
          whole = line;
          if (std::smatch found; std::regex_search(whole, found, form->pattern) && !stages.contains(found[1])) {
            all.push_back({number, form->name, found[1], ""});
          }
        }
      }
      if (versions.empty()) {
        continue;
      }
      whole = line;
      std::vector<std::pair<std::size_t, std::size_t>> sources; // the addresses of something to read
      if (line.contains("http")) {
        for (std::sregex_iterator found(whole.begin(), whole.end(), address), none; found != none; ++found) {
          const std::string url = found->str();
          const auto begin = static_cast<std::size_t>(found->position());
          sources.emplace_back(begin, begin + url.size());
          const std::size_t path = url.find('/', url.find("//") + 2);
          if (
            path != std::string::npos && !url.contains("/Draiget/scfa-re/") && std::regex_search(url, download) &&
            !VersionsIn(url.substr(path)).empty()
          ) {
            all.push_back({number, kAddress, url, ""});
          }
        }
      }
      std::string low;
      for (const VersionAt& version : versions) {
        if (version.value.size() == 64) {
          all.push_back({number, kDigest, version.value, ""});
          continue;
        }
        if (tells || std::ranges::any_of(sources, [&](const auto& source) {
          return version.begin >= source.first && version.begin < source.second;
        })) {
          continue;
        }
        const Name* name = NameBefore(names, line, version.begin);
        // What a comment says of another release is a fact about that one, and so is what a guide says of another tool.
        if (name != nullptr && (!isDocument || name->row.starts_with("ALL ")) && !IsVersionOf(version.value, *name)) {
          name = nullptr;
        }
        const bool distinct = std::ranges::count(version.value, '.') >= 2 || version.value.size() >= 7;
        if (name == nullptr && distinct) {
          for (const Name& one : names) {
            if (!one.ofSystem && IsVersionOf(version.value, one)) {
              low = low.empty() ? Low(whole) : low;
              if (low.contains(one.name)) {
                name = &one;
                break;
              }
            }
          }
        }
        if (name != nullptr) {
          all.push_back({number, kText, name->name + " " + version.value, name->row});
        }
      }
    }
    return all;
  }

  // ---- The files ----

  std::string TextOf(
    const std::string& file
  )
  {
    std::ifstream in(kSource / file, std::ios::binary | std::ios::ate);
    std::string text(static_cast<std::size_t>(std::max<std::streamoff>(in.tellg(), 0)), '\0');
    in.seekg(0);
    in.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (text.substr(0, 8000).contains('\0')) { // a picture or a table of bytes, as Git decides it
      return "";
    }
    std::erase(text, '\r');
    return text;
  }

  /** The files that Git knows in this checkout, or that a commit would add. */
  const std::vector<std::string>& Tracked()
  {
    static const std::vector<std::string> files = [] {
      std::vector<std::string> all;
      const std::string said = Output("git -C \"" + kSource.string() + "\" -c core.quotePath=false ls-files --cached");
      for (const auto& [number, line] : Lines(said)) {
        if (std::filesystem::is_regular_file(kSource / line)) {
          all.push_back(line);
        }
      }
      return all;
    }();
    return files;
  }

  /** The files that this change differs in from upstream's master, or nothing when all of them count. */
  const std::optional<std::vector<std::string>>& Changed()
  {
    static const std::optional<std::vector<std::string>> files = []() -> std::optional<std::vector<std::string>> {
      const std::string root = kSource.generic_string();
      const std::string said = Prints("\"-DSCFA_ROOT=" + root + "\" -P \"" + root + "/tests/launch/changed.cmake\"");
      std::vector<std::string> all;
      for (const auto& [number, line] : Lines(said)) {
        if (!line.starts_with("changed ")) {
          return std::nullopt;
        }
        all.push_back(line.substr(8));
      }
      return all;
    }();
    return files;
  }

  /** What to look at: the changed files, and all when the rows, or what finds the declarations, are among them. */
  std::vector<std::string> ToLookAt(
    const std::vector<std::string>& tracked,
    const std::optional<std::vector<std::string>>& changed
  )
  {
    static const std::set<std::string> decide{
      kTools,
      "tests/launch/VersionRules.cpp",
      "tests/launch/Versions.h",
      "tests/launch/Rules.h",
      "tests/launch/changed.cmake",
      "cmake/launch/change.cmake",
      "cmake/launch/steps.cmake",
      ".github/dependabot.yml"
    };
    if (!changed) {
      return tracked;
    }
    if (std::ranges::any_of(*changed, [&](const std::string& file) {
      return decide.contains(file);
    })) {
      std::set<std::string> all(tracked.begin(), tracked.end()); // and what is new and not yet added to Git
      all.insert(changed->begin(), changed->end());
      return {all.begin(), all.end()};
    }
    return *changed;
  }

  // ---- Judging ----

  using Facts = std::map<std::string, Declarations>;

  /** The folders in which Dependabot looks, by its ecosystems. */
  std::map<std::string, std::set<std::string>> DependabotOf(
    const std::string& text
  )
  {
    static const std::regex start(R"(^ *- package-ecosystem: *([\w-]+).*)");
    static const std::regex folders(R"(^ *director(?:y|ies): *(.*))");
    std::map<std::string, std::set<std::string>> all;
    std::string ecosystem;
    for (const auto& [number, line] : Lines(text)) {
      std::smatch found;
      if (std::regex_match(line, found, start)) {
        ecosystem = found[1];
      } else if (std::regex_match(line, found, folders)) {
        std::istringstream names(std::regex_replace(found[1].str(), std::regex(R"([\[\]",])"), " "));
        for (std::string name; names >> name;) {
          all[ecosystem].insert(name);
        }
      }
    }
    return all;
  }

  /** The addresses that the rows of the libraries give, with their versions. */
  std::set<std::string> AddressesOf(
    const Tools& tools
  )
  {
    std::set<std::string> all;
    for (const auto& [name, tool] : tools) {
      if (const auto urls = tool.find("URL"); urls != tool.end()) {
        for (const std::string& url : urls->second) {
          all.insert(std::regex_replace(url, std::regex("<release>"), ValueOf(tools, name)));
        }
      }
    }
    return all;
  }

  /** Whether a row gives this digest to this very address. */
  bool IsDigestOf(
    const Tools& tools,
    const std::string& digest,
    const std::string& address
  )
  {
    return std::ranges::any_of(tools, [&](const auto& tool) {
      const auto urls = tool.second.find("URL");
      const auto digests = tool.second.find("SHA256");
      if (urls == tool.second.end() || digests == tool.second.end()) {
        return false;
      }
      std::string name = "any"; // the word before the address, when the row has several
      for (const std::string& word : urls->second) {
        if (!word.contains("://")) {
          name = word;
          continue;
        }
        const auto at = std::ranges::find(digests->second, name);
        if (
          std::regex_replace(word, std::regex("<release>"), ValueOf(tools, tool.first)) == address &&
          at != digests->second.end() && std::next(at) != digests->second.end() && *std::next(at) == digest
        ) {
          return true;
        }
      }
      return false;
    });
  }

  /** What Docker or Go cannot read from the rows: a copy, which has to be equal. */
  bool IsCopy(
    const Tools& tools,
    const std::string& file,
    const Declaration& one
  )
  {
    static const std::regex docker(R"((.*/)?Dockerfile|.*\.ya?ml)");
    if (one.form == "an image") {
      return one.what.starts_with("scfa-") || one.what == "scratch" || // of our own
        std::ranges::any_of(tools, [&](const auto& tool) {
        return ValueOf(tools, tool.first) == one.what && one.what.contains("@sha256:");
      });
    }
    if (one.form == kAdded) {
      const std::size_t space = one.what.find(' ');
      return IsDigestOf(tools, one.what.substr(0, space), one.what.substr(space + 1));
    }
    if (file.ends_with("go.mod")) {
      return one.what == "go " + VersionIn(ValueOf(tools, "IMAGE go"));
    }
    if (one.form == kText) { // in the line of an image that is compared as a whole
      return ValueOf(tools, one.row).contains("@sha256:") && std::regex_match(file, docker);
    }
    if (std::regex_match(file, docker)) {
      return one.form == kDigest ? ValuesOf(tools).contains(one.what)
                                 : one.form == kAddress && AddressesOf(tools).contains(one.what);
    }
    return false;
  }

  /** The declarations without a home, and with two. */
  Breaches Homeless(
    const Facts& facts,
    const Tools& tools,
    const std::string& dependabot
  )
  {
    const auto raised = DependabotOf(dependabot);
    Breaches breaches;
    for (const auto& [file, declarations] : facts) {
      if (file == kTools) {
        continue;
      }
      for (const Manifest& manifest : Manifests()) {
        if (std::regex_match(file, std::regex(manifest.files))) {
          const std::string folder = "/" + file.substr(0, file.find('/') == std::string::npos ? 0 : file.rfind('/'));
          const auto known = raised.find(manifest.ecosystem);
          const bool looks = known != raised.end() && std::ranges::any_of(known->second, [&](const std::string& one) {
            return folder == one || (manifest.ecosystem == "gradle" && folder.starts_with(one + "/"));
          });
          if (!looks) {
            breaches.push_back(
              {file,
               1,
               "Dependabot does not look into " + folder,
               "nobody hears of newer releases of what this file names, and it grows old without a word",
               "Add the folder to `" + manifest.ecosystem + "` in .github/dependabot.yml" + kOneFile}
            );
          }
        }
      }
      for (const Declaration& one : declarations) {
        const bool elsewhere = std::ranges::any_of(Homes(), [&](const Elsewhere& home) {
          return home.forms.contains(one.form) && (home.text.empty() || home.text == one.what) &&
            std::regex_match(file, std::regex(home.files));
        });
        const bool fetcher = one.form == kFetch && std::ranges::any_of(Fetchers(), [&](const Fetcher& known) {
          return std::regex_match(file, std::regex(known.files));
        });
        if (elsewhere || fetcher || IsCopy(tools, file, one)) {
          continue;
        }
        std::string why = "nobody hears of a newer one, and nobody compares what comes with a digest";
        std::string todo = kLibraryRow;
        if (one.form == kText) {
          why = "it stays behind when " + one.row + " is raised, and is still believed";
          todo = std::string("Leave it out and link ") + kTools + ", or the source at that release (/blob/<release>/)";
        } else if (one.form == kFetch) {
          why = "what comes this way can come in any version, without a digest";
          todo = "Fetch it with scfa_download and a row (cmake/ScfaDownloads.cmake), or name the file in Fetchers with "
                 "the reason (tests/launch/VersionRules.cpp)";
        } else if (one.form == kAdded) {
          why = "Docker takes whatever bytes the server gives that day";
          todo = "Write `ADD --checksum=sha256:<digest> <address>`, both equal to those of a row";
        } else if (one.form == kManifest) {
          why = "no rule knows yet who raises the versions in it";
          todo = "Take the versions from the rows, or let Dependabot read it and add its kind to Manifests "
                 "(tests/launch/VersionRules.cpp)";
        } else if (one.form == kDigest) {
          why = "a digest belongs to a version, and both stand in one row";
        }
        for (const Form& form : Forms()) {
          todo = form.name == one.form ? form.todo : todo;
        }
        breaches.push_back({file, one.line, one.form + ": " + one.what, why, todo + kOneFile});
      }
    }
    return breaches;
  }

  /** The lists above that nothing needs any more. Only a look at all files can tell. */
  Breaches NeedlessHomes(
    const Facts& facts,
    const Tools& tools
  )
  {
    Breaches breaches;
    const auto has = [&](const std::string& files, const std::function<bool(const Declaration&)>& wanted) {
      const std::regex which(files);
      return std::ranges::any_of(facts, [&](const auto& file) {
        return std::regex_match(file.first, which) && std::ranges::any_of(file.second, wanted);
      });
    };
    const auto needless = [&](const std::string& what, const std::string& list) {
      breaches.push_back(
        {"tests/launch/VersionRules.cpp",
         1,
         "nothing needs " + what + " in " + list,
         "an exception that waits hides the next mistake",
         "Delete its line"}
      );
    };
    for (const Elsewhere& home : Homes()) {
      for (const std::string& form : home.forms) {
        if (!has(home.files, [&](const Declaration& one) {
          return one.form == form && (home.text.empty() || home.text == one.what);
        })) {
          needless(home.files + " for " + form, "Homes");
        }
      }
    }
    for (const Fetcher& fetcher : Fetchers()) {
      if (!has(fetcher.files, [&](const Declaration& one) {
        return one.form == kFetch;
      })) {
        needless(fetcher.files, "Fetchers");
      }
    }
    for (const auto& [name, tool] : tools) {
      // The check of the Linux package reads the rows linux-check-* itself.
      if (
        name.starts_with("IMAGE ") && !name.starts_with("IMAGE linux-check-") &&
        !has(".*", [&](const Declaration& one) {
        return one.form == "an image" && one.what == ValueOf(tools, name);
      })
      ) {
        breaches.push_back(
          {kTools,
           1,
           name + " is used by no file",
           "it is raised for nothing",
           "Delete the row, or write its image where it runs"}
        );
      }
    }
    return breaches;
  }

  /** Rows of libraries and images that lack something, or that have a second place among the rows. */
  Breaches RowsWithGaps(
    const Texts& texts
  )
  {
    Breaches breaches;
    const Tools tools = ToolsOf(texts);
    std::map<std::string, std::string> projects;
    std::set<std::string> patches;
    for (const Command& row : CommandsOf(texts, R"(cmake/settings/tools\.cmake)")) {
      const bool library = row.name == "scfa_library";
      const bool ofTool = row.name == "scfa_tool";
      if (!library && !ofTool && row.name != "scfa_image") {
        continue;
      }
      const std::string name = ofTool ? row.At(0) + " " + row.At(1) : (library ? "LIBRARY " : "IMAGE ") + row.At(0);
      const auto& tool = tools.at(name);
      const auto wrong = [&](const std::string& what, const std::string& why, const std::string& todo) {
        breaches.push_back({kTools, row.line, name + " " + what, why, todo + kOneFile});
      };
      const std::string release = ValueOf(tools, name);
      const auto digests = tool.find("SHA256");
      const bool unchecked = ValueOf(tools, name, "UNCHECKED").size() >= 5;
      if (ofTool) {
        static const std::regex digest("[0-9a-f]{64}");
        const bool has = digests != tool.end() && std::ranges::any_of(digests->second, [](const std::string& word) {
          return std::regex_match(word, digest);
        });
        if (!has && !unchecked && !tool.contains("SIGNED") && !release.contains("@sha256:")) {
          wrong(
            "has no digest and does not say why",
            "whoever can change the file at its address changes what we build with",
            "Add SHA256 <system> <digest>, or UNCHECKED with the reason"
          );
        }
        continue;
      }
      if (!tool.contains("NEWEST") && !tool.contains("HELD")) {
        wrong(
          "has neither NEWEST nor HELD",
          "tool-updates.yml cannot say that a newer one is out, and nobody can tell why it does not ask",
          "Add NEWEST <where to ask>, or HELD with the reason"
        );
      }
      if (ValueOf(tools, name, "FOR").size() < 5) {
        wrong(
          "does not say what it is FOR", "nobody can tell whether it is still needed", "Add FOR \"<what it does here>\""
        );
      }
      if (!library) {
        if (!std::regex_match(release, std::regex(R"([\w./-]+:[\w.-]+@sha256:[0-9a-f]{64})"))) {
          wrong(
            "has no digest",
            "whoever can change the tag changes what our servers run",
            "Write <image>:<tag>@sha256:<digest>"
          );
        }
        continue;
      }
      if (ValueOf(tools, name, "LICENSE").empty()) {
        wrong("has no LICENSE", "whoever passes the game on has to know it", "Add LICENSE \"<licence>\"");
      }
      if (!tool.contains("TEXT") && ValueOf(tools, name, "UNTOLD").size() < 5) {
        wrong(
          "has neither TEXT nor UNTOLD",
          "the packages would hold the library and not its licence, which most of them ask for",
          "Add TEXT <systems, or all> <the file with its licence, below dependencies/>, or UNTOLD with the reason"
        );
      }
      const std::vector<std::string> licences = tool.contains("TEXT") ? tool.at("TEXT") : std::vector<std::string>{};
      for (std::size_t i = 0; i < licences.size(); i += 2) {
        static const std::regex systems(
          "all|(windows|linux(-x64|-arm64)?|macos|android)(,(windows|linux(-x64|-arm64)?|macos|android))*"
        );
        const std::string file = i + 1 < licences.size() ? licences[i + 1] : "";
        const std::string folder = file.substr(0, file.find('/'));
        const std::vector<std::string> urls = tool.contains("URL") ? tool.at("URL") : std::vector<std::string>{};
        const bool ours = "LIBRARY " + folder == name || std::ranges::contains(urls, folder);
        if (!std::regex_match(licences[i], systems) || !file.contains('/') || !ours) {
          wrong(
            "has TEXT " + licences[i] + " " + file + ", which is no file of its own for systems we know",
            "a package would go out without its licence",
            "Write TEXT <windows, linux, macos and android with commas, or all> <a file of its folder in "
            "dependencies/>; "
            "linux-x64 and linux-arm64 where the two differ"
          );
        }
      }
      if (tool.contains("SUBMODULE")) {
        if (!std::regex_match(ValueOf(tools, name, "COMMIT"), std::regex("[0-9a-f]{40}"))) {
          wrong(
            "is a submodule without its COMMIT",
            "nobody sees when only one of the two is raised",
            "Add COMMIT <the 40 digits>"
          );
        }
      } else if (!tool.contains("URL")) {
        wrong(
          "has neither URL nor SUBMODULE",
          "nobody knows where it comes from",
          "Add URL <address> and SHA256 any <digest>"
        );
      }
      std::string part = "any"; // the word before an address, when the row has several
      for (const std::string& word : tool.contains("URL") && !unchecked ? tool.at("URL") : std::vector<std::string>{}) {
        if (!word.contains("://")) {
          part = word;
        } else if (digests == tool.end() || !std::ranges::contains(digests->second, part)) {
          wrong(
            "has no digest for " + word,
            "whoever can change the file at that address changes what we build with",
            "Add SHA256 " + part + " <digest>, or UNCHECKED with the reason"
          );
        }
      }
      for (const std::string key : {"URL", "MIRROR", "FOLDER", "FILE"}) {
        for (const std::string& value : tool.contains(key) ? tool.at(key) : std::vector<std::string>{}) {
          if (release.contains('.') && value.contains(release)) {
            wrong(
              "repeats its version in " + key,
              "one of the two is forgotten when it is raised",
              "Write <release> in its place"
            );
          }
        }
      }
      for (const std::string& patch : tool.contains("PATCH") ? tool.at("PATCH") : std::vector<std::string>{}) {
        if (
          !patches.insert(patch).second ||
          !std::filesystem::exists(kSource / "dependencies/patches" / (patch + ".patch"))
        ) {
          wrong(
            "names the patch " + patch + ", which is not there or belongs to another row",
            "the configure stops at it",
            "Name a file of dependencies/patches, without .patch"
          );
        }
      }
      // A second row for a project is right only when another library decides its version.
      static const std::regex project(R"(https://github\.com/([\w.-]+/[\w.-]+)/.*)");
      std::smatch found;
      const std::string url = tool.contains("URL") ? tool.at("URL").back() : "";
      if (std::regex_match(url, found, project) && !ValueOf(tools, name, "NEWEST").starts_with("pin:")) {
        if (const auto [other, first] = projects.emplace(found[1], name); !first) {
          wrong(
            "is a second row of " + found[1].str() + ", beside " + other->second,
            "one of the two is forgotten when it is raised",
            "Give the first row another URL, with a name before it"
          );
        }
      }
    }
    return breaches;
  }

  /** The patches that no row names. */
  Breaches PatchesOfNobody(
    const Texts& texts
  )
  {
    std::set<std::string> named;
    for (const auto& [name, tool] : ToolsOf(texts)) {
      if (const auto patches = tool.find("PATCH"); patches != tool.end()) {
        named.insert(patches->second.begin(), patches->second.end());
      }
    }
    Breaches breaches;
    for (const auto& file : std::filesystem::directory_iterator(kSource / "dependencies/patches")) {
      const std::string name = file.path().filename().string();
      if (name.ends_with(".patch") && !named.contains(name.substr(0, name.size() - 6))) {
        breaches.push_back(
          {"dependencies/patches/" + name,
           1,
           "no row names it",
           "the configure does not apply it, and who reads it believes that it does",
           std::string("Add PATCH ") + name.substr(0, name.size() - 6) + " to the row of its library in " + kTools}
        );
      }
    }
    return breaches;
  }

  /** The submodules whose commit in Git is not the one of their row. `links` is what `git ls-files -s` says. */
  Breaches SubmodulesThatDiffer(
    const Tools& tools,
    const std::string& links
  )
  {
    std::map<std::string, std::string> rows; // of each folder
    for (const auto& [name, tool] : tools) {
      if (tool.contains("SUBMODULE")) {
        rows[ValueOf(tools, name, "SUBMODULE")] = name;
      }
    }
    static const std::regex link(R"(^160000 ([0-9a-f]{40}) \d\t(.+)$)");
    Breaches breaches;
    std::size_t seen = 0;
    for (const auto& [number, line] : Lines(links)) {
      std::smatch found;
      if (!std::regex_match(line, found, link)) {
        continue;
      }
      ++seen;
      const auto row = rows.find(found[2]);
      if (row == rows.end()) {
        breaches.push_back(
          {".gitmodules",
           1,
           "a submodule without a row: " + found[2].str(),
           "nobody hears of a newer release of it",
           std::string("Add scfa_library with SUBMODULE and COMMIT in ") + kTools + kOneFile}
        );
      } else if (ValueOf(tools, row->second, "COMMIT") != found[1]) {
        breaches.push_back(
          {kTools,
           1,
           row->second + " names another commit than Git has for " + found[2].str(),
           "its RELEASE and its reasons are those of another state than the one that is built",
           "Write COMMIT " + found[1].str() + " with its RELEASE, or move the submodule to that of the row"}
        );
      }
    }
    if (seen != rows.size()) {
      breaches.push_back(
        {kTools,
         1,
         "a row names a submodule that Git does not have",
         "nothing fetches it",
         "Delete the row, or its SUBMODULE"}
      );
    }
    return breaches;
  }

  // ---- The tests ----

  std::size_t looked = 0; // the files that were read for facts

  Facts FactsOf(
    const std::vector<std::string>& files,
    const Tools& tools
  )
  {
    const std::vector<Name> names = NamesOf(tools);
    // Some parts for each thread, as files differ in length, and no thread for a handful of them.
    const std::size_t threads = std::max(1U, std::thread::hardware_concurrency());
    const std::size_t size = std::max<std::size_t>(16, files.size() / (4 * threads) + 1);
    std::vector<std::vector<std::string>> parts;
    for (const std::string& file : files) {
      if (parts.empty() || parts.back().size() == size) {
        parts.emplace_back();
      }
      parts.back().push_back(file);
    }
    const auto found = AskedAtOnce(parts, [&](const std::vector<std::string>& part) {
      Facts facts;
      for (const std::string& file : part) {
        facts[file] = LookAt(file, TextOf(file), names);
      }
      return facts;
    });
    Facts facts;
    for (const Facts& part : found) {
      looked += part.size();
      facts.insert(part.begin(), part.end());
    }
    return facts;
  }

  const std::string& Dependabot()
  {
    static const std::string text = TextOf(".github/dependabot.yml");
    return text;
  }

  /** What the rule says of one file with this text. */
  Breaches Of(
    const std::string& file,
    const std::string& text
  )
  {
    const Tools tools = ToolsOf(Checkout());
    return Homeless({{file, LookAt(file, text, NamesOf(tools))}}, tools, Dependabot());
  }

  void ExpectFoundIn(
    const Breaches& breaches,
    const std::string& part
  )
  {
    EXPECT_TRUE(
      std::ranges::any_of(
        breaches,
        [&](const Breach& breach) {
      return breach.what.contains(part);
    }
      )
    ) << "nothing about "
      << part << ", only:\n"
      << Tell(breaches);
  }

  TEST(
    VersionRules,
    EachVersionHasOneHome
  )
  {
    const Tools tools = ToolsOf(Checkout());
    const std::vector<std::string> files = ToLookAt(Tracked(), Changed());
    const Facts facts = FactsOf(files, tools);
    EXPECT_EQ(looked, files.size()) << "a file is read twice, or not at all";
    Breaches breaches = Homeless(facts, tools, Dependabot());
    if (files.size() >= Tracked().size()) { // more when the change deletes a file
      const Breaches needless = NeedlessHomes(facts, tools);
      breaches.insert(breaches.end(), needless.begin(), needless.end());
    }
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
  }

  TEST(
    VersionRules,
    EachVersionHasOneHome_FindsEach
  )
  {
    for (const Form& form : Forms()) {
      ExpectFoundIn(Of(form.file, form.planted + "\n"), form.name);
    }
    const Tools tools = ToolsOf(Checkout());
    const std::string sum = std::string(63, 'a') + "1";
    const std::string sdl = ValueOf(tools, "LIBRARY SDL3");
    struct Plant
    {
      std::string file;
      std::string line;
      std::string part;
    };
    const std::string llvm = ValueOf(tools, "LINUX llvm");
    const std::string jar = std::regex_replace(
      tools.at("LIBRARY netlab-javafx").at("URL").at(1),
      std::regex("<release>"),
      ValueOf(tools, "LIBRARY netlab-javafx")
    );
    const std::string image = ValueOf(tools, "LINUX image");
    const std::string ubuntu = image.substr(0, image.find('@'));
    for (const Plant& plant : std::vector<Plant>{
           // addresses
           {"tools/new/get.sh", "x=https://github.com/a/b/releases/download/v1.2.3/b.zip", kAddress},
           {"tools/new/get.py", "x = 'https://github.com/a/b/archive/" + sum.substr(24) + ".tar.gz'", kAddress},
           {"src/online/New.cpp", "  get(\"https://a.org/b-1.2.tar.xz\");", kAddress},
           {"docs/new.html", "<script src=\"https://cdn.jsdelivr.net/npm/a@1.2.3/a.js\">", kAddress},
           // images: with another version than the row, without a digest, without any version
           {"tools/desync-server/compose.yaml", "    image: golang:1.2.3", "an image: golang:1.2.3"},
           {"tools/new/Dockerfile", "FROM --platform=linux/amd64 debian", "an image: debian"},
           {"tools/new/k8s.yaml", "        - image: a.io/b/c:latest", "an image: a.io/b/c:latest"},
           {".github/workflows/new.yml", "    container: ubuntu:99.04", "an image: ubuntu:99.04"},
           // by hand
           {".github/workflows/new.yml", "      - run: npm install -g thing@4.5", "installed by hand"},
           {"scripts/new.ps1", "winget install --id Kitware.CMake --version 9.9.9", "installed by hand"},
           {"docs/new.md", "Type `sdkmanager \"platforms;android-99\"`.", "installed by hand"},
           {"tools/go.mod", "go 1.2.3", "the number of an SDK or of a language: go 1.2.3"},
           // digests and texts
           {"tools/new/get.py", "SUM = '" + sum + "'", kDigest},
           {"docs/new.md", "The window comes from SDL 2.0.1.", "sdl 2.0.1"},
           {"docs/new.md", "It is [GoogleTest](https://a.org/x) release v9.9", "googletest 9.9"},
           {"src/new/New.h", "// SDL " + sdl + " draws it", "sdl " + sdl},
           {"src/new/New.h", "// draws with " + sdl + " of SDL3", sdl},
           {"scripts/new.bat", "rem Mbed TLS 1.2.3", "mbed tls 1.2.3"},
           {"docs/new.md", "Type `llvm-" + llvm.substr(0, llvm.find('.')) + "`.", "a version in a text: llvm "},
           {"docs/new.md", "Install LLVM " + llvm + ".", "llvm " + llvm},
           {"docs/new.md", "In the `" + ubuntu + "` container.", "a version in a text: ubuntu "},
           // forms that nobody knows
           {"tools/new/vcpkg.json", "{}", kManifest},
           {"tools/new/pyproject.toml", "[project]", kManifest},
           {"tools/new/package.json", "{}", "Dependabot does not look into /tools/new"},
           {"tools/new/get.sh", "curl -fsSL -o b.zip \"$address\"", kFetch},
           {"tools/new/get.py", "    urllib.request.urlretrieve(address, name)", kFetch},
           {"cmake/New.cmake", "  file(DOWNLOAD \"${address}\" b.zip)", kFetch},
           {"tools/new/Dockerfile", "ADD https://a.org/b.jar /b", kFetch},
           {"tools/netcompare/Dockerfile", "ADD --chmod=644 \\\n  " + jar + " /b", kAdded},
           {"tools/netcompare/Dockerfile", "ADD --checksum=sha256:" + sum + " " + jar + " /b", kAdded},
           {"tools/new/Dockerfile", "FROM a AS b\nFROM alpine:3.99 AS c", "an image: alpine:3.99"},
           {"tools/new/Dockerfile", "FROM --platform=$A --x=y localhost:5000/img:1", "an image: localhost:5000/img:1"},
           {"tools/new/Dockerfile", "COPY --from=alpine:3.99 /a /b", "an image: alpine:3.99"},
           {".github/workflows/new.yml", "    container: {image: alpine:3.99}", "an image: alpine:3.99"},
           {".github/workflows/new.yml", "    container: {options: -t, image: alpine:3.99}", "an image: alpine:3.99"},
           {"docs/new.md", "Built with Go " + VersionIn(ValueOf(tools, "IMAGE go")) + ".", "a version in a text: go "},
           {"cmake/New.cmake", "# as clang " + llvm + " does", "clang " + llvm},
           {"tools/new/get.ps1", "  Invoke-WebRequest $address -OutFile b", kFetch},
         }) {
      ExpectFoundIn(Of(plant.file, plant.line + "\n"), plant.part);
    }
    // What is right stays right, and what is no version is none.
    for (const Plant& plant : std::vector<Plant>{
           {"tools/new/Dockerfile", "FROM " + ValueOf(tools, "IMAGE go") + " AS build", ""},
           {"tools/go.mod", "go " + VersionIn(ValueOf(tools, "IMAGE go")), ""},
           {"tools/new/Dockerfile", "FROM " + ValueOf(tools, "IMAGE go") + " AS build\nFROM build AS verify", ""},
           {"tools/netcompare/Dockerfile",
            "ADD --checksum=sha256:" + tools.at("LIBRARY netlab-javafx").at("SHA256").at(1) + " \\\n  " + jar + " /b",
            ""},
           {"cmake/New.cmake", "# clang " + llvm.substr(0, llvm.find('.')) + " has a fault here", ""},
           {"tools/dashboard/package.json", "    \"typescript\": \"" + ValueOf(tools, "ALL typescript") + "\",", ""},
           {"docs/new.md", "Windows 11, clang-tidy, myllvm " + llvm + ", LLVM " + llvm + "9 and LLVM's 2 parts.", ""},
           {"docs/new.md", "See https://github.com/libsdl-org/SDL/blob/release-2.0.1/x.c.", ""},
           {"docs/changelog/x.md", "SDL is " + sdl + " now.", ""},
           {"docs/new.md", "[SDL](https://libsdl.org) takes 2.5 ms of 16.6.", ""},
           {"src/new/New.cpp", "  const float zlib = 1.2f; // SDL 2.0.1 had a fault here", ""},
           {"cmake/New.cmake", "target_link_libraries(x dependencies/zlib)", ""},
           {"scripts/new.sh", "# curl -o x https://a.org/b", ""},
         }) {
      const Breaches said = Of(plant.file, plant.line + "\n");
      EXPECT_TRUE(said.empty()) << plant.line << "\n" << Tell(said);
    }
    // An exception that hides nothing any more, and a row that nobody uses.
    const Breaches needless = NeedlessHomes({}, tools);
    ExpectFoundIn(needless, "in Homes");
    ExpectFoundIn(needless, "in Fetchers");
    ExpectFoundIn(needless, "IMAGE go is used by no file");
  }

  TEST(
    VersionRules,
    OnlyTheChangeIsLookedAt
  )
  {
    const std::vector<std::string> tracked{"a.cpp", "b.md", "c/Dockerfile", kTools};
    using Files = std::vector<std::string>;
    EXPECT_EQ(ToLookAt(tracked, Files{"b.md"}), Files{"b.md"});
    EXPECT_EQ(ToLookAt(tracked, std::nullopt), tracked);
    // What is new is looked at beside all the others, also before Git knows it.
    const std::vector<std::string> beside = ToLookAt(tracked, Files{kTools, "new/Dockerfile"});
    EXPECT_TRUE(std::ranges::contains(beside, "new/Dockerfile"));
    EXPECT_EQ(beside.size(), tracked.size() + 1);
    for (const char* const file :
         {kTools, "tests/launch/VersionRules.cpp", "cmake/launch/change.cmake", ".github/dependabot.yml"}) {
      EXPECT_TRUE(std::ranges::contains(ToLookAt(tracked, Files{"b.md", file}), "a.cpp"))
        << file << " changes what the others are compared with";
    }
    const std::size_t before = looked;
    const Facts facts = FactsOf({"README.md"}, ToolsOf(Checkout()));
    EXPECT_EQ(looked - before, 1);
    EXPECT_EQ(facts.size(), 1);
    EXPECT_GT(Tracked().size(), 5000) << "Git names too few files";
  }

  /** The texts and scripts that name a word of the rows which no row has: a word goes, and its readers stay. */
  Breaches WordsOfNoRow(
    const Texts& texts
  )
  {
    std::set<std::string> known;
    for (const auto& [name, row] : ToolsOf(texts)) {
      known.insert(name.substr(0, name.find(' ')));
      for (const auto& [word, values] : row) {
        known.insert(word);
      }
    }
    static const std::regex named(
      R"(`([A-Z]{3,})`,?[^`\n]{0,40}(?:`[A-Za-z -]+`[^`\n]{0,20})?`?\[?`?[a-z/]*tools\.cmake|\btool [A-Z]+ [a-z0-9-]+ "?([A-Z0-9]+)\b)"
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (file.starts_with("docs/changelog") || file.starts_with("tests/launch/")) {
        continue;
      }
      for (std::sregex_iterator at(text.begin(), text.end(), named), end; at != end; ++at) {
        const std::string word = (*at)[1].matched ? (*at)[1].str() : (*at)[2].str();
        if (!known.contains(word)) {
          breaches.push_back(
            {file,
             1 + static_cast<int>(std::count(text.begin(), text.begin() + at->position(), '\n')),
             "names `" + word + "`, which no row of cmake/settings/tools.cmake has",
             "a reader looks for it in vain, and a script stops",
             "Name the word that the rows have today; the head of that file lists them"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    VersionRules,
    EachWordOfARowThatATextNamesIsThere
  )
  {
    ExpectKept(WordsOfNoRow);
  }

  TEST(
    VersionRules,
    EachWordOfARowThatATextNamesIsThere_FindsEach
  )
  {
    ExpectFound(
      WordsOfNoRow,
      Planted(Checkout(), "CONTRIBUTING.md", "from `RELEASE` of", "from `FLOOR` of"),
      "CONTRIBUTING.md",
      "names `FLOOR`"
    );
    ExpectFound(
      WordsOfNoRow,
      Planted(Checkout(), "tools/linux/toolchain.sh", "tool ALL ninja RELEASE", "tool ALL ninja FLOOR"),
      "tools/linux/toolchain.sh",
      "names `FLOOR`"
    );
  }

  Breaches RowsOfLibraries(
    const Texts& texts
  )
  {
    Breaches breaches = RowsWithGaps(texts);
    const Breaches patches = PatchesOfNobody(texts);
    breaches.insert(breaches.end(), patches.begin(), patches.end());
    return breaches;
  }

  constexpr const char* kPorted = "docs/reference/ported-code.txt";

  /** Files with the notice of another project's licence that the packages' list of such code does not name. */
  Breaches PortedCodeUntold(
    const Texts& texts
  )
  {
    static const std::regex notice(
      R"(Permission is hereby granted|Permission to use, copy, modify|Redistribution and use in source)"
    );
    Breaches breaches;
    for (const auto& [name, text] : texts) {
      if (name != kPorted && std::regex_search(text, notice) && !texts.at(kPorted).contains("  in " + name + "\n")) {
        breaches.push_back(
          {name,
           1,
           "has the notice of another project's licence, and " + std::string(kPorted) + " does not name the file",
           "that notice has to go out with each copy of the game, and the packages hold only what stands there",
           "Add `  in " + name + "` there, with the notice"}
        );
      }
    }
    return breaches;
  }

  /** The list, and the sources that a package's programs and scripts are made from. */
  Texts WithSources()
  {
    Texts texts;
    Read(texts, kPorted);
    const std::regex sources(R"(.*(\.(h|hpp|cpp|c|inl|lua|fx|hlsl)|/LICENSE))");
    Read(texts, "src", sources);
    Read(texts, "data/scfa", sources);
    return texts;
  }

  TEST(
    VersionRules,
    PortedCodeIsTold
  )
  {
    const Breaches breaches = PortedCodeUntold(WithSources());
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
  }

  TEST(
    VersionRules,
    PortedCodeIsTold_FindsEach
  )
  {
    Texts texts = WithSources();
    texts["src/x.cpp"] = "// Permission is hereby granted, free of charge";
    ExpectFound(PortedCodeUntold, texts, "src/x.cpp", "does not name the file");
  }

  TEST(
    VersionRules,
    EachLibraryIsToldInFull
  )
  {
    ExpectKept(RowsOfLibraries);
    const std::string links = Output("git -C \"" + kSource.string() + "\" ls-files --stage dependencies");
    const Breaches breaches = SubmodulesThatDiffer(ToolsOf(Checkout()), links);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
  }

  TEST(
    VersionRules,
    EachLibraryIsToldInFull_FindsEach
  )
  {
    const auto plant = [](const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(RowsOfLibraries, Planted(Checkout(), kTools, from, to), kTools, part);
    };
    const std::string go = ValueOf(ToolsOf(Checkout()), "IMAGE go");
    plant("  NEWEST github:libsdl-org/SDL\n", "", "LIBRARY SDL3 has neither NEWEST nor HELD");
    plant("  LICENSE \"zlib\"\n", "", "has no LICENSE");
    plant("  TEXT all plog/LICENSE\n", "", "LIBRARY plog has neither TEXT nor UNTOLD");
    plant("  TEXT all plog/", "  TEXT all zstd/", "LIBRARY plog has TEXT all zstd/LICENSE");
    plant("  TEXT all plog/", "  TEXT window plog/", "LIBRARY plog has TEXT window plog/LICENSE");
    plant("  FOR \"the tests, without gmock\"\n", "", "LIBRARY googletest does not say what it is FOR");
    plant("  COMMIT 99", "  HELD 99", "without its COMMIT");
    plant(
      "SDL3-<release>.tar.gz", "SDL3-" + ValueOf(ToolsOf(Checkout()), "LIBRARY SDL3") + ".tar.gz", "repeats its version"
    );
    plant("  PATCH sdl3_scfa_android_background\n", "  PATCH nothing\n", "names the patch nothing");
    plant(go, go.substr(0, go.find('@')), "IMAGE go has no digest");
    const Tools tools = ToolsOf(Checkout());
    const std::string jar = ValueOf(tools, "LIBRARY netlab-javafx", "SHA256");
    plant("  SHA256 " + jar + " ", "  SHA256 other ", "LIBRARY netlab-javafx has no digest for https://");
    plant("  SHA256 any " + tools.at("LIBRARY mermaid").at("SHA256").back(), "", "LIBRARY mermaid has no digest for ");
    plant("  UNCHECKED \"a computer brings its own, and nothing here downloads one\")", ")", "ALL java has no digest");
    plant(
      "  NEWEST pin:dxc:external/DirectX-Headers\n", "  HELD \"x\"\n", "is a second row of microsoft/DirectX-Headers"
    );
    ExpectFound(
      RowsOfLibraries,
      Planted(Checkout(), kTools, "  PATCH lunasvg_scfa_blur\n", ""),
      "dependencies/patches/lunasvg_scfa_blur.patch",
      "no row names it"
    );

    const std::string commit(40, 'a');
    const Tools one{{"LIBRARY a", {{"RELEASE", {"1.2"}}, {"SUBMODULE", {"dependencies/a"}}, {"COMMIT", {commit}}}}};
    EXPECT_TRUE(SubmodulesThatDiffer(one, "160000 " + commit + " 0\tdependencies/a\n").empty());
    ExpectFoundIn(
      SubmodulesThatDiffer(one, "160000 " + std::string(40, 'b') + " 0\tdependencies/a\n"), "another commit"
    );
    ExpectFoundIn(SubmodulesThatDiffer(one, "160000 " + commit + " 0\tdependencies/b\n"), "without a row");
    ExpectFoundIn(SubmodulesThatDiffer(one, "100644 " + commit + " 0\tdependencies/a\n"), "that Git does not have");
  }
} // namespace
