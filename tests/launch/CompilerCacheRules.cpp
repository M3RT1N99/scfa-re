// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
//
// The compiler cache (cmake/ScfaCompilerCache.cmake) never gives an object of other code. In the simulation such an
// object is a desync with every other player, and nothing in the build would tell.
#include "Rules.h"

#include <future>

namespace
{
  using namespace rules;

  constexpr const char* kCache = "cmake/ScfaCompilerCache.cmake";
  constexpr const char* kCompile = "cmake/ScfaCompile.sh";
  constexpr const char* kPreprocess = "cmake/ScfaPreprocess.sh";
  constexpr const char* kPosix = "cmake/ScfaPosix.cmake";
  constexpr const char* kWindows = "cmake/ScfaCompilerCacheWindows.cmake";

  // What decides which object is taken. One row for each setting, option and check, so that a failure says what it is
  // for. https://ccache.dev/manual/latest.html#_configuration_options
  const std::vector<Need> kNeeds{
    // ---- ccache's settings ----
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "direct_mode=false"},
     "in direct mode ccache asks only whether the headers of last time are the same. A new header that hides one of "
     "them is not seen, and the object of the old code comes back"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "depend_mode=false"},
     "this mode, too, looks only at the headers of last time and misses a new one that hides another"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "compiler_check=content"},
     "by size and time two compilers look the same: Homebrew gives every build of a package the same times"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "extra_files_to_hash=${_scfa_compared_files}"},
     "the libraries of the compiler, the SDK and this file's own options would not count, and after an update of one "
     "of them the old objects come back"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "ignore_options="},
     "an option that the developer's own configuration names there would not count"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "ignore_headers_in_manifest="},
     "a header that the developer's own configuration names there would not count"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "compiler=", "compiler_type=auto"},
     "the developer's own configuration could name another compiler than the build has"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "base_dir=${PROJECT_SOURCE_DIR}", "absolute_paths_in_stderr=true"},
     "each checkout would compile everything for itself, or a message would name another checkout's files"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "hard_link=false"},
     "the object in the build folder would be the one in the cache, and a tool that changes it there changes it for "
     "every checkout"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "namespace=scfa-re"},
     "`scfa clean cache` empties this namespace. Without it the objects of other projects go, or none"},
    {kCache,
     "",
     "set",
     {"_scfa_ccache_settings", "sloppiness=time_macros"},
     "ccache leaves out every source with a precompiled header without it, nearly all of the engine's. Any further "
     "sloppiness lets something change that would not count"},

    // ---- What counts as the compiler does ----
    {kCache,
     "",
     "file",
     {"GLOB", "*/libLLVM*", "*/libclang-cpp*", "*_ignorelist.txt"},
     "a clang from a package of LLVM keeps its code in these libraries, so an update of them alone changes objects"},
    {kCache,
     "",
     "string",
     {"REGEX", "MATCHALL", "Configuration file: *"},
     "clang takes options from a configuration file, which is in no command"},
    {kCache,
     "",
     "list",
     {"APPEND", "_scfa_compiler_files", "${CMAKE_OSX_SYSROOT}/SDKSettings.json"},
     "another SDK has other headers, and every object holds its version"},
    {kCache,
     "",
     "set",
     {"_scfa_compared_files", "${CMAKE_CURRENT_LIST_FILE}", "${_scfa_compiler_files}"},
     "ccache compares that an option like -ffile-prefix-map is there, but not what it says, which is in this file"},

    // ---- The options that go with it ----
    {kCache,
     "",
     "add_compile_options",
     {"*-frewrite-includes*"},
     "code that has only moved would get the object with its old lines and columns, and a debugger shows the wrong "
     "ones"},
    {kCache,
     "",
     "add_compile_options",
     {"*-fpch-preprocess*"},
     "the definitions on the command line are not in the text that ccache compares: without this another one finds the "
     "old object"},
    {kCache,
     "",
     "add_compile_options",
     {"*-fdebug-default-version=4*"},
     "the fifth version of the debug information has a digest of each header, which a text does not give: the object "
     "would not be the one that the compiler makes of the files"},
    {kCache,
     "",
     "add_compile_options",
     {"*-ffile-prefix-map=${PROJECT_SOURCE_DIR}/=>",
      "*-ffile-prefix-map=${_scfa_checkout}/=>",
      "*-ffile-prefix-map=${CMAKE_BINARY_DIR}/=>",
      "*-ffile-compilation-dir=.>"},
     "an object would name the folder of the checkout that compiled it first, and the debugger, coverage and __FILE__ "
     "of every other one would show that checkout's files"},
    {kCache,
     "",
     "add_compile_options",
     {"*-U__DATE__*", "*-U__TIME__*", "*-U__TIMESTAMP__*"},
     "with sloppiness=time_macros a source that uses one of these gets the time of another build. Without the macro it "
     "does not compile"},

    // ---- The guard in the compiler's place ----
    {kCache,
     "",
     "foreach",
     {"_scfa_language", "C", "CXX", "OBJC", "OBJCXX"},
     "the sources of a language that is missing compile without the cache or without its guard"},
    {kCache,
     "",
     "set",
     {"CMAKE_${_scfa_language}_COMPILER_LAUNCHER",
      "*/ScfaCompile.sh",
      "${CMAKE_BINARY_DIR}",
      "${_scfa_files}",
      "${SCFA_CCACHE}",
      "${_scfa_ccache_settings}"},
     "without ScfaCompile.sh a header that is saved during a compile leaves the object of its new text under the name "
     "of the old one. Without the settings the developer's own configuration decides"},
    {kCompile,
     "",
     "sh",
     {"prefix_command=${0##*/}", "path=${0%/*}"},
     "ccache would start the compiler itself, which reads the files once more, and one may have been saved meanwhile"},
    {kCompile,
     "",
     "sh",
     {"prefix_command_cpp=ScfaPreprocess.sh"},
     "ccache would write the whole text of each source to the drive to compare it, more than 20 GB for one build"},
    {kCompile, "", "sh", {"SCFA_COMPILE_CCACHE=$3"}, "ScfaPreprocess.sh would have no program for the digest"},
    {kCompile,
     "",
     "sh",
     {"tee", "/dev/fd/4", "*as_compiler", "--hash-file"},
     "the compiler has to get the same bytes as the digest, by one reading of the files"},
    {kCompile,
     "",
     "sh",
     {"read=0", "passed-on=0", "compiled=0", "$named;"},
     "ccache keeps the object unless this script fails. It has to when the text is not whole, or is not the one that "
     "names the object"},
    {kCompile,
     "",
     "sh",
     {"-ivfsoverlay", "$SCFA_COMPILE_FILES", "-main-file-name", "-"},
     "the compiler would open a file beside the text, one that #embed names, and the object would keep its old bytes"},
    {kCompile,
     "",
     "sh",
     {"*inc(bin|lude)*", "embeds=1"},
     "the assembler opens a file past the list of the compiler, and the object would keep its old bytes"},
    {kCompile,
     "",
     "sh",
     {"*$PWD/pgo/profile-*.profdata)"},
     "somebody may write to another profile while the compiler reads it, and its digest names the object"},
    {"cmake/ScfaPgoNames.cmake",
     "scfa_pgo_profile",
     "set",
     {"local", "${folder}/profile-${made}.profdata"},
     "a configure during a build would write to the profile that the compiler reads, and an object would be of the new "
     "one under the digest of the old one"},
    {"cmake/ScfaApplySettings.cmake",
     "",
     "scfa_pgo_profile",
     {"SCFA_PGO_PROFILE_USED"},
     "every object of the game would be compiled without the cache"},
    {kCache,
     "",
     "scfa_write_compile_files",
     {"${SCFA_PGO_PROFILE_USED}", "${CMAKE_BINARY_DIR}/${SCFA_PGO_NAMES_USED}"},
     "the compiler could not open the profile, and every object of the game would be compiled without the cache"},
    {"cmake/ScfaCompileFiles.cmake",
     "scfa_write_compile_files",
     "set",
     {"ignored", "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/settings/memory-ignored.txt"},
     "the compiler could not open the list, and every object of the memory tests would be compiled without the cache"},
    {kCompile,
     "",
     "sh",
     {"-fprofile-remapping-file=*)", "--ccache-skip"},
     "ccache refuses the option, and every object of the Android game would be compiled without the cache"},
    {"cmake/ScfaPgoNames.cmake",
     "scfa_pgo_profile",
     "string",
     {"MD5", "made", "${id} ${rules} ${CMAKE_CXX_COMPILER} ${CMAKE_CXX_COMPILER_VERSION} ${checkout}"},
     "with the folder of each checkout in the profile's name a second one would find nothing in the cache"},
    {kCompile,
     "",
     "sh",
     {"-fprofile-use=$PWD/pgo/profile-*)", "-fprofile-use=${1#-fprofile-use=$PWD/}"},
     "ccache counts the folder of the profile, and a second checkout would compile the whole game again"},
    {kCompile,
     "",
     "sh",
     {"-fcoverage-mapping", "object="},
     "clang counts the regions of a coverage report in the lines of the text, and the report would show other lines"},
    {kCache,
     "",
     "set",
     {"CMAKE_DISABLE_PRECOMPILE_HEADERS", "ON"},
     "nobody compares what is in a precompiled header, and it would be made for nothing: ScfaCompile.sh gives the "
     "compiler the whole text"},
    {kPreprocess,
     "",
     "sh",
     {"$SCFA_COMPILE_CCACHE", "--hash-file", "-"},
     "ccache compares only this digest of the source's text"},
    {kPreprocess,
     "",
     "sh",
     {"$digest", "$SCFA_COMPILE_TEXT"},
     "ScfaCompile.sh would not know which text names the object, and would keep none"},
    {kPreprocess,
     "",
     "sh",
     {"$status"},
     "when the compiler ends halfway, the digest is that of half a text, and other sources begin with the same half"},
    {kPreprocess,
     "",
     "sh",
     {"*0-9a-f*", "${#digest}"},
     "an empty answer, or a message in its place, would be the same digest for every source"},
    // ---- Windows: the program ScfaCompile.cpp, whose rules CompileProgramTests.cpp asks ----
    {kCache,
     "",
     "set",
     {"_scfa_hash_dir", "hash_dir=false"},
     "ccache would count the folder of the checkout, and a second one would compile everything again"},
    {kCache,
     "",
     "add_compile_options",
     {"*-ffile-compilation-dir=.*", "*-gno-codeview-command-line*", "*/Brepro*"},
     "each object would hold its folder, its command or its time, so none could be compared with one that was made "
     "without the cache"},
    {kCache,
     "",
     "add_compile_options",
     {"*/clang:-ffile-prefix-map=*"},
     "each object would name the folder of its checkout"},
    {kCache,
     "",
     "add_link_options",
     {"/PDBSOURCEPATH:${_scfa_checkout}"},
     "the linker would put the build folder before each name, so a debugger would find no source"},
    {kWindows,
     "",
     "set",
     {"SCFA_CHECKOUT_AS_COMPILED"},
     "the stored profile has the path of each source in its names. With another path than the compiler gets, functions "
     "are compiled as if nobody had measured them, and nothing tells"},
    {kCache,
     "",
     "set",
     {"CMAKE_${_scfa_language}_COMPILER_LAUNCHER", "${_scfa_program}", "${SCFA_CCACHE}", "${_scfa_ccache_settings}"},
     "without the program ccache refuses every source, and a header that is saved during a compile leaves the object "
     "of "
     "its new text under the name of the old one"},

    // ---- Which ccache ----
    {"cmake/ScfaFindCcache.cmake",
     "scfa_find_ccache",
     "if",
     {"_version", "VERSION_LESS", "SCFA_CCACHE_OLDEST"},
     "an older ccache ignores a setting that it does not know, and says nothing"},
    {"cmake/ScfaFindCcache.cmake",
     "scfa_find_ccache",
     "_scfa_ask_ccache",
     {"${_settings}", "recache=true", "prefix_command=", "prefix_command_cpp=", "-c"},
     "only a compile through ccache shows whether its cache can be written. Without it every compile would fail"},
  };

  TEST(
    CompilerCacheRules,
    NothingThatDecidesAnObjectIsLeftOut
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
  }

  TEST(
    CompilerCacheRules,
    NothingThatDecidesAnObjectIsLeftOut_FindsEachWord
  )
  {
    ExpectEveryWordCounts(kNeeds);
  }

  /** Each setting has one value: ccache takes the last one, so a second one would undo the first. */
  Breaches SettingsThatUndoAnother(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const Command& command : CommandsOf(texts, kCache)) {
      if (command.At(0) != "_scfa_ccache_settings" && command.At(1) != "_scfa_ccache_settings") {
        continue;
      }
      std::set<std::string> names;
      for (const Word& word : command.words) {
        const std::size_t equals = word.text.find('=');
        if (
          equals != std::string::npos && (command.name != "set" || !names.insert(word.text.substr(0, equals)).second)
        ) {
          breaches.push_back(
            {command.file,
             command.line,
             word.text + " after the setting was made already",
             "ccache takes the last value, so the one above, which keeps a wrong object out, counts no more",
             "Keep one value of each setting, all in the one list"}
          );
        }
        if (std::regex_search(word.text, std::regex("^(prefix_command|prefix_command_cpp|path)="))) {
          breaches.push_back(
            {command.file,
             command.line,
             word.text + " in the list",
             "ccache takes the last value, and this list comes after what cmake/ScfaCompile.sh gives. ccache would "
             "then "
             "start the compiler past the scripts that keep a wrong object out",
             "Leave this setting to cmake/ScfaCompile.sh"}
          );
        }
        if (word.text.starts_with("sloppiness=") && word.text != "sloppiness=time_macros") {
          breaches.push_back(
            {command.file,
             command.line,
             word.text,
             "each kind of sloppiness is a change that would not count",
             "Leave it at time_macros, which is safe only because the time macros do not compile here"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    CompilerCacheRules,
    NoSettingUndoesAnother
  )
  {
    ExpectKept(SettingsThatUndoAnother);
  }

  TEST(
    CompilerCacheRules,
    NoSettingUndoesAnother_FindsIt
  )
  {
    const auto plant = [](const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(SettingsThatUndoAnother, Planted(Checkout(), kCache, from, to), kCache, part);
    };
    plant("namespace=scfa-re", "namespace=scfa-re direct_mode=true", "direct_mode=true");
    plant("", "\nlist(APPEND _scfa_ccache_settings depend_mode=true)\n", "depend_mode=true");
    plant("namespace=scfa-re", "namespace=scfa-re prefix_command_cpp=", "prefix_command_cpp=");
    plant("sloppiness=time_macros", "\"sloppiness=time_macros,locale\"", "locale");
  }

  /** Every script that runs in a compile is one of the files that ccache compares. */
  Breaches ScriptsThatDoNotCount(
    const Texts& texts
  )
  {
    std::set<std::string> known;
    int line = 0;
    for (const Command& command : CommandsOf(texts, kCache)) {
      if (command.name == "foreach" && command.Has(std::regex("^ScfaCompile\\.sh$"))) {
        line = command.line;
        for (const Word& word : command.words) {
          known.insert("cmake/" + word.text);
        }
      }
    }
    Breaches breaches;
    std::vector<std::string> scripts{kCompile};
    for (std::size_t index = 0; index < scripts.size(); ++index) {
      const std::string script = scripts[index]; // the list grows
      if (!known.contains(script)) {
        breaches.push_back(
          {kCache,
           line,
           script + " runs in a compile and is not in extra_files_to_hash",
           "after a mistake in it is corrected, the objects that it let in still come back",
           "Add its name to the foreach that fills _scfa_compared_files"}
        );
      }
      const auto text = texts.find(script);
      if (text == texts.end()) {
        continue;
      }
      static const std::regex name(R"(Scfa[A-Za-z]+\.(cmake|sh))");
      for (const Command& command : CommandsOf({*text}, ".*")) {
        for (const Word& word : command.words) {
          if (
            std::smatch match; std::regex_search(word.text, match, name) &&
            std::ranges::find(scripts, "cmake/" + match.str()) == scripts.end()
          ) {
            scripts.push_back("cmake/" + match.str());
          }
        }
      }
    }
    return breaches;
  }

  TEST(
    CompilerCacheRules,
    EveryScriptOfACompileCounts
  )
  {
    ExpectKept(ScriptsThatDoNotCount);
  }

  TEST(
    CompilerCacheRules,
    EveryScriptOfACompileCounts_FindsANewOne
  )
  {
    const Texts planted = Planted(Checkout(), kCompile, "", "\n. \"${0%/*}/ScfaNew.sh\"\n");
    ExpectFound(ScriptsThatDoNotCount, planted, kCache, "cmake/ScfaNew.sh");
  }

  const std::vector<Never> kNevers{
    {R"((cmake|tests)/.*(\.cmake|CMakeLists\.txt)|CMakeLists\.txt)",
     "set|list|set_property|set_target_properties|target_.*",
     "_COMPILER_LAUNCHER|RULE_LAUNCH_COMPILE",
     R"(cmake/ScfaCompilerCache\.cmake .*)",
     "a launcher takes the place of ScfaCompile.sh, and with it goes all that keeps a wrong object out",
     "Set launchers only in cmake/ScfaCompilerCache.cmake",
     "set_target_properties(scfa_sim PROPERTIES CXX_COMPILER_LAUNCHER ccache)"},
    {R"(cmake/.*|CMakeLists\.txt|launch/.*|scfa(\.cmd)?)",
     ".*",
     R"(CCACHE_(SLOPPINESS|DIRECT|DEPEND|NODIRECT|COMPILERCHECK|IGNOREOPTIONS|EXTRAFILES|PCH_EXTSUM|BASEDIR)\b)",
     "",
     "the settings of ccache stand on its command line, where each one is explained. From the environment they would "
     "hold in one terminal and not in the next",
     "Set it in _scfa_ccache_settings in cmake/ScfaCompilerCache.cmake",
     "set(ENV{CCACHE_SLOPPINESS} pch_defines)"},
    {R"(cmake/ScfaPreprocess\.sh)",
     "sh",
     R"((^| )(tee|mktemp|sed|grep|head|tail|tr|awk|cut)( |$))",
     "",
     "a program between the compiler and the digest can give two texts one digest, or write the text to the drive",
     "Let the compiler write into `ccache --hash-file -` and nothing else",
     "tee text"},
    {R"(cmake/ScfaPgoNames\.cmake)",
     ".*",
     "SCFA_CHECKOUT_AS_COMPILED|SCFA_COMPILER_CACHE|CCACHE",
     "",
     "the text of this file counts in the name of each prepared profile, so an edit for the cache alone changes the "
     "commands of every released game",
     "Write it in cmake/ScfaCompilerCacheWindows.cmake (scfa_pgo_profile_as_compiled)",
     "if(SCFA_CHECKOUT_AS_COMPILED)"},
    {R"(cmake/settings/tools\.cmake)",
     "scfa_tool",
     R"(^ALL ccache RELEASE ([0-3]\.|4\.([0-9]|1[0-3])( |$)|ANY))",
     "",
     "ccache before 4.14 does not know every setting that keeps a wrong object out, and says nothing about it",
     "Leave it at 4.14 or newer",
     "scfa_tool(ALL ccache RELEASE 4.9 FREE \"builds\" NEWEST github:ccache/ccache)"},
  };

  TEST(
    CompilerCacheRules,
    NothingGoesAroundTheGuard
  )
  {
    ExpectKept([](const Texts& texts) {
      return Found(texts, kNevers);
    });
  }

  TEST(
    CompilerCacheRules,
    NothingGoesAroundTheGuard_FindsEachWay
  )
  {
    ExpectEachIsFound({kNevers[0], kNevers[1]}, kPosix);
    ExpectEachIsFound({kNevers[2]}, kPreprocess);
    ExpectEachIsFound({kNevers[3]}, "cmake/ScfaPgoNames.cmake");
    ExpectEachIsFound({kNevers[4]}, "cmake/settings/tools.cmake");
  }

  /** The cache is on before the first target: a target takes the launchers that are there when it is made. */
  Breaches TargetsBeforeTheCache(
    const Texts& texts
  )
  {
    static const std::regex target("add_library|add_executable|add_subdirectory|scfa_build_once");
    const std::string todo = "Keep include(ScfaCompilerCache) above the first target of the file";
    for (const Command& command : CommandsOf(texts, kPosix)) {
      if (command.name == "include" && command.Has(std::regex("ScfaCompilerCache"))) {
        return {};
      }
      if (std::regex_match(command.name, target)) {
        return {
          {kPosix,
           command.line,
           command.name + "(" + command.At(0) + " ...) before the compiler cache",
           "a target takes the launchers that are set when it is made, so this one never uses the cache",
           todo}
        };
      }
    }
    return {{kPosix, 1, "no include(ScfaCompilerCache)", "nothing is compiled through the cache", todo}};
  }

  TEST(
    CompilerCacheRules,
    IsOnBeforeTheFirstTarget
  )
  {
    ExpectKept(TargetsBeforeTheCache);
  }

  TEST(
    CompilerCacheRules,
    IsOnBeforeTheFirstTarget_FindsAnEarlierOne
  )
  {
    Texts planted = Checkout();
    std::string& text = planted[kPosix];
    text = "add_library(scfa_early INTERFACE)\n" + text;
    ExpectFound(TargetsBeforeTheCache, planted, kPosix, "scfa_early");
    text.clear();
    ExpectFound(TargetsBeforeTheCache, planted, kPosix, "no include");
  }

  // ---- Which builds use it ----

  /** On in every preset of the launch commands, off in every other: those make the builds that others get. */
  Breaches PresetsWithTheWrongCache(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    Breaches breaches;
    if (presets.launch.size() < 2) {
      breaches.push_back(
        {kPresets,
         1,
         "no preset is made from launch-base",
         "the launch commands have no build settings",
         "Let the presets of scfa-re inherit launch-base"}
      );
    }
    for (const auto& [name, preset] : presets.byName) {
      const std::string value = presets.Value(name, "SCFA_COMPILER_CACHE");
      const bool cached = presets.launch.contains(name);
      if (cached && value != "ON") {
        breaches.push_back(
          {kPresets,
           presets.LineOf(name),
           name + " has the compiler cache off",
           "every checkout and every new build folder compiles the engine again",
           "Let it inherit launch-base, and set SCFA_COMPILER_CACHE nowhere else"}
        );
      } else if (!cached && !value.empty() && value != "OFF") {
        breaches.push_back(
          {kPresets,
           presets.LineOf(name),
           name + " has the compiler cache on",
           "this preset is no launch command's, so it may make a build for players, which is made of "
           "nothing but its sources",
           "Leave it off here. A build of your own takes the presets of scfa-re"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CompilerCacheRules,
    IsOnInThePresetsOfTheLaunchCommandsOnly
  )
  {
    ExpectKept(PresetsWithTheWrongCache);
  }

  TEST(
    CompilerCacheRules,
    IsOnInThePresetsOfTheLaunchCommandsOnly_FindsBothMistakes
  )
  {
    const auto plant = [](const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(PresetsWithTheWrongCache, Planted(Checkout(), kPresets, from, to), kPresets, part);
    };
    const std::string record = "\"SCFA_MODE\": \"RECORD\""; // the first one is not for the commands
    plant("\"SCFA_COMPILER_CACHE\": \"ON\"", "\"SCFA_COMPILER_CACHE\": \"OFF\"", "has the compiler cache off");
    plant(record, "\"SCFA_COMPILER_CACHE\": \"ON\", " + record, "has the compiler cache on");
  }

  /** No workflow, and no script that makes a release, uses the cache or a preset that has it. */
  Breaches ReleasesFromTheCache(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    std::string names = "SCFA_(COMPILER|LINKER)_CACHE(?!=OFF)";
    for (const std::string& preset : presets.launch) {
      names += "|" + preset + "(?![A-Za-z0-9-])";
    }
    const std::regex wrong(names);
    static const std::regex files(
      R"(\.github/workflows/(nightly|replay|parity)-.*|tools/(release|linux)/.*|cmake/toolchains/.*)"
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!std::regex_match(file, files)) {
        continue;
      }
      std::istringstream lines(text);
      int number = 0;
      for (std::string line; std::getline(lines, line);) {
        ++number;
        const std::string code = line.substr(0, line.find('#'));
        if (std::smatch match; std::regex_search(code, match, wrong)) {
          breaches.push_back(
            {file,
             number,
             match.str() + " in a build that is not a developer's own",
             "what players get, and what a check compares with it, is compiled from its sources and "
             "nothing else",
             "Take a preset that is not made from launch-base"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    CompilerCacheRules,
    NoReleaseOrWorkflowUsesIt
  )
  {
    ExpectKept(ReleasesFromTheCache);
  }

  TEST(
    CompilerCacheRules,
    NoReleaseOrWorkflowUsesIt_FindsBothWays
  )
  {
    const std::string file = ".github/workflows/nightly-release.yml";
    for (const char* const step : {"cmake --preset macos-arm64-play", "cmake --preset x -DSCFA_COMPILER_CACHE=ON"}) {
      ExpectFound(
        ReleasesFromTheCache,
        Planted(Checkout(), file, "", std::string("\n      - run: ") + step + "\n"),
        file,
        "in a build that is not a developer's own"
      );
    }
  }

  /** Off unless a preset asks for it. */
  Breaches DefaultOfTheCache(
    const Texts& texts
  )
  {
    for (const Command& command : CommandsOf(texts, kCache)) {
      if (command.name == "option" && command.At(0) == "SCFA_COMPILER_CACHE" && command.At(2) == "OFF") {
        return {};
      }
    }
    return {
      {kCache,
       1,
       "SCFA_COMPILER_CACHE is not OFF by default",
       "a build for players would use the cache without anybody asking for it",
       "Keep option(SCFA_COMPILER_CACHE ... OFF). The presets of scfa-re turn it on"}
    };
  }

  TEST(
    CompilerCacheRules,
    IsOffByDefault
  )
  {
    ExpectKept(DefaultOfTheCache);
  }

  TEST(
    CompilerCacheRules,
    IsOffByDefault_FindsAnotherDefault
  )
  {
    ExpectFound(
      DefaultOfTheCache, Planted(Checkout(), kCache, "is installed\" OFF)", "is installed\" ON)"), kCache, "not OFF"
    );
  }

  // ---- The sources ----

  /** A definition that holds a folder of the checkout makes another object of every source that gets it. */
  Breaches DefinitionsWithAFolder(
    const Texts& texts
  )
  {
    static const std::regex wide("target_compile_definitions|add_compile_definitions|add_definitions");
    // The large targets, whose objects are worth it. A small one that somebody adds may do as it likes.
    static const std::regex large(R"(scfa_(sim|client|client_objs)|mbed\w*|\$\{.*)");
    static const std::regex folder(R"((PROJECT|CMAKE|CMAKE_CURRENT)_(SOURCE|BINARY|LIST)_DIR\}|SCFA_[A-Z_]*_DIR\})");
    Breaches breaches;
    for (const Command& command : CommandsOf(texts, R"(cmake/.*(\.cmake|CMakeLists\.txt)|tests/(setup|launch)/.*)")) {
      const bool all = command.name != "target_compile_definitions";
      if (
        std::regex_match(command.name, wide) && command.Has(folder) && (all || std::regex_match(command.At(0), large))
      ) {
        breaches.push_back(
          {command.file,
           command.line,
           command.name + "(" + command.At(0) + " ...) with a folder of this checkout",
           "every source of the target is compiled with it, so no other checkout finds any of its "
           "objects in the cache",
           "Give it to the source that reads it: set_property(SOURCE <file> APPEND PROPERTY "
           "COMPILE_DEFINITIONS ...)"}
        );
      }
    }
    return breaches;
  }

  TEST(
    CompilerCacheRules,
    AFolderOfTheCheckoutIsDefinedOnlyForItsReader
  )
  {
    ExpectKept(DefinitionsWithAFolder);
  }

  TEST(
    CompilerCacheRules,
    AFolderOfTheCheckoutIsDefinedOnlyForItsReader_FindsAWholeTarget
  )
  {
    const std::string planted =
      "\ntarget_compile_definitions(scfa_sim PRIVATE \"A=\\\"${PROJECT_SOURCE_DIR}/a\\\"\")\n";
    ExpectFound(DefinitionsWithAFolder, Planted(Checkout(), kPosix, "", planted), kPosix, "scfa_sim");
  }

#if !SCFA_PLATFORM_WINDOWS // which compiles without ScfaCompile.sh
  // Whoever goes back to compiling the files themselves loses the first and the second case: the compiler must get the
  // text whose digest names the object, and see no other file.
  TEST(
    CompilerCacheRules,
    TheCompilerGetsTheTextThatNamesTheObject
  )
  {
    std::ifstream list(kSource / "cmake/ScfaCompileFiles.json.in");
    std::string files;
    for (std::string line; std::getline(list, line);) {
      files += line;
    }
    EXPECT_TRUE(files.contains(R"("redirecting-with": "redirect-only")"))
      << "the compiler would open the files that the list leaves out, and an object would keep the old bytes of one";
    const std::string got = "the compiler sees only the text\nit reads: ";
    EXPECT_EQ(
      Output("sh \"" + (kSource / "tests/launch/compile.sh").generic_string() + "\""),
      "the same text:\n" + got + "int a;\nkept\n" +                  //
        "saved meanwhile:\n" + got + "int b;\nnot kept\n" +          //
        "half a text:\n" + got + "int a;\nnot kept\n" +              //
        "a mistake:\nnot kept\n" +                                   // the compiler of the files says what is wrong
        "a word like it:\n" + got + "// list.includesText\nkept\n" + //
        "an embedded file:\n" + got + "asm(\".incbin x\");\nnot kept\n"
    ) << "In the simulation an object of other code than its name says is a desync with every other player "
         "(docs/reference/SWITCHES.md, \"A file that is saved during a compile\").";
  }

  /** The command that compiles <source> in this build, from the compiler on, without the object and the source last. */
  std::string CompileCommand(
    const std::string& source
  )
  {
    std::ifstream commands(std::string(SCFA_TEST_BUILD) + "/compile_commands.json");
    std::string command;
    for (std::string line; std::getline(commands, line);) {
      if (line.contains("\"command\": ")) {
        command = line;
      } else if (line.contains("\"file\": ") && line.contains("/" + source + "\"")) {
        command = command.substr(command.find(": \"") + 3);
        command.resize(command.rfind('"'));
        command = std::regex_replace(command, std::regex(R"(\\(.))"), "$1");
        // What the cache's builds have not: a launcher before the compiler, and a precompiled header.
        if (const std::size_t launcher = command.find(" namespace=scfa-re "); launcher != std::string::npos) {
          command.erase(0, launcher + 19);
        }
        const std::size_t file = line.find(": \"") + 3;
        const std::string options = std::regex_replace(
          command,
          std::regex(
            R"( -Winvalid-pch| -Xclang -include(-pch)? -Xclang \S+| -include \S*cmake_pch\S*| -[oc] \S+| -M\S*( [^- ]\S*)?)"
          ),
          ""
        );
        return options + " %options% \"" + line.substr(file, line.rfind('"') - file) + "\"";
      }
    }
    return "";
  }

  // Whoever changes how the cache compiles sees here, on each system and in each way to build, whether an object of
  // the text is still the one of the files.
  TEST(
    CompilerCacheRules,
    TheObjectOfTheTextIsTheOneOfTheFiles
  )
  {
    struct Case
    {
      std::string source;
      std::string options;
      std::future<std::string> got;
    };
    const char* const small = "src/moho/math/Vector3f.cpp";
    std::vector<Case> cases;
    for (const char* const source :
         {"src/scfa/core/algorithms/Cluster.cpp",
          "src/legacy/math/Libm.cpp",
          "src/moho/task/CTaskThread.cpp",
          "src/moho/math/MathReflection.cpp",
          "dependencies/zlib/adler32.c"}) {
      cases.push_back({source, "", {}});
    }
    for (const char* const kind : {"-g", "-fsanitize=address -g", "-fsanitize=thread -g", "-fsanitize=undefined -g"}) {
      cases.push_back({small, kind, {}});
    }
    const std::string profile = SCFA_TEST_PROFILE; // the one of the list
    cases.push_back({small, "-fno-profile-instr-generate -w -fprofile-use=" + profile, {}});
    for (Case& one : cases) {
      std::string command = CompileCommand(one.source);
      ASSERT_FALSE(command.empty()) << one.source << " is not in " SCFA_TEST_BUILD "/compile_commands.json";
      // A build for coverage goes without the cache (cmake/ScfaCompile.sh), as its counters and regions name the text.
      // Here it stands for the build without them.
      const std::string counters =
        command.contains(" -fcoverage-mapping ") ? "-fno-coverage-mapping -fno-profile-instr-generate " : "";
      const std::string options = counters + "-frewrite-includes -fdebug-default-version=4 -gno-record-command-line " +
        (one.options.empty() ? "" : "-fno-sanitize=all " + one.options);
      command.replace(command.find("%options%"), 9, options);
      const std::string script = (kSource / "tests/launch/same-object.sh").generic_string();
      const std::string run = "cd \"" SCFA_TEST_BUILD "\" && SCFA_COMPILE_FILES=\"" SCFA_TEST_COMPILE_FILES "\" sh \"" +
        script + "\" " + command;
      one.got = std::async(std::launch::async, Output, run);
    }
    for (Case& one : cases) {
      EXPECT_EQ(one.got.get(), "the same object\n")
        << one.source << " " << one.options
        << "\nccache would hand out an object that the compiler does not make of the "
        << "files (docs/reference/SWITCHES.md, \"A file that is saved during a compile\"). A way to build for which "
           "that cannot "
        << "be helped goes without the cache, as the one for coverage does in cmake/ScfaCompile.sh.";
    }
  }
#endif
} // namespace
