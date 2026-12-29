// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
// Engine addition: https://github.com/Draiget/scfa-re/issues/610
//
// The options of the compiler and the linker: that they stand in cmake/settings alone and reach each build, that a
// preset names what it is for and decides nothing else, and that a direct virtual call cannot reach the wrong class.
// That the commands of a build really hold the options is looked at in each build, by cmake/ScfaCheckSettings.cmake.
#include "Rules.h"

#include <array>

namespace
{
  using namespace rules;

  constexpr const char* kApply = "cmake/ScfaApplySettings.cmake";
  constexpr const char* kCheck = "cmake/ScfaCheckSettings.cmake";

  const std::vector<Need> kNeeds{
    {"CMakeLists.txt",
     "",
     "scfa_choose_mode",
     {},
     "each preset would be built without a mode, so without its switches"},
    {kApply, "", "add_compile_options", {"${_scfa_options}"}, "no option of cmake/settings would reach the compiler"},
    {kApply, "", "add_link_options", {"${_scfa_options}"}, "no option of cmake/settings would reach the linker"},
    {kApply,
     "",
     "if",
     {"_scfa_operation", "STREQUAL", "fused"},
     "a processor's option could bring back an operation that rounds once, and its players would leave the others' "
     "game"},
    {kApply, "", "scfa_pgo_profile", {}, "nobody would learn that a stored profile no longer fits the engine"},
    {kApply,
     "",
     "set_property",
     {"CMAKE_CONFIGURE_DEPENDS", "${_scfa_stored}"},
     "a new profile would leave every object as it was"},
    {kApply,
     "",
     "add_compile_definitions",
     {"SCFA_PGO_PROFILE_ID=*"},
     "a new profile would leave every object as it was"},
    {"cmake/ScfaCodegen.cmake",
     "",
     "target_compile_options",
     {"scfa_codegen", "${_scfa_options}"},
     "the engine's libraries would lose the options for equal results"},
    {"cmake/ScfaCodegen.cmake",
     "scfa_check_settings",
     "add_dependencies",
     {"engine_check"},
     "a build with other options would go through unseen"},
    {"cmake/ScfaCodegen.cmake",
     "scfa_check_settings",
     "_scfa_check_profile",
     {},
     "a profile that no longer fits would be noticed on some ways to build and not on others"},
    {"cmake/ScfaCodegen.cmake",
     "_scfa_check_profile",
     "add_dependencies",
     {"profile_check"},
     "a profile that no longer fits would be noticed on some ways to build and not on others"},
    {"cmake/ScfaApplySettings.cmake",
     "",
     "message",
     {"FATAL_ERROR", "*cannot read*"},
     "a profile that LLVM cannot read would stop the configure with the bare words of a tool"},
    {"CMakeLists.txt", "", "scfa_check_settings", {}, "a build with other options would go through unseen"},
    {"CMakeLists.txt",
     "",
     "add_compile_definitions",
     {"$<$<CONFIG:Debug>:_ITERATOR_DEBUG_LEVEL=0>"},
     "GoogleTest would have another size of each container than the engine, so no test program of a debug build would "
     "link"},
  };

  // ---- Which presets have them ----

  /** A preset that turns a switch by itself, against its mode: each one with its reason. */
  const std::map<std::string, std::set<std::string>> kOwnSwitches{
    {"clang-x64-release-server", {"SCFA_PROFILE", "SCFA_RELEASED"}}, // the profile is of the game without server mode
    {"clang-x86-release-server", {"SCFA_PROFILE", "SCFA_RELEASED"}},
    {"android-x64-release", {"SCFA_RELEASED"}},    // only emulators run it, so nobody gets it
    {"release-base", {"SCFA_WARNINGS_AS_ERRORS"}}, // no package without it, whatever the folder says
  };

  /** CMake only prints its warnings, in the middle of hundreds of lines, unless the preset makes errors of them. */
  Breaches PresetsThatPassWarningsOfCMake(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    Breaches breaches;
    for (const auto& [name, preset] : presets.byName) {
      std::vector<std::string> all = presets.MadeOf(name);
      all.push_back(name);
      for (const char* const kind : {"dev", "deprecated"}) {
        if (!std::ranges::any_of(all, [&](const std::string& one) {
          const auto* const errors = presets.byName.at(one).Get("errors");
          return errors != nullptr && errors->Bool(kind);
        })) {
          breaches.push_back(
            {kPresets,
             presets.LineOf(name),
             name + " lets a warning of CMake pass (" + kind + ")",
             "nobody would read it (docs/rules/a-warning-stops-the-build.md)",
             "Inherit a preset with \"errors\", or give it \"errors\": { \"dev\": true, \"deprecated\": true }"}
          );
        }
      }
    }
    return breaches;
  }

  /** Each preset <system>-release builds what people get, has a twin -plain for comparing, and no preset decides alone.
   */
  Breaches PresetsThatDecideAlone(
    const Texts& texts
  )
  {
    const Presets presets(texts);
    Breaches breaches;
    const auto wrong = [&](const std::string& name, const std::string& what, const char* why, const std::string& todo) {
      breaches.push_back({kPresets, presets.LineOf(name), name + what, why, todo});
    };
    std::set<std::string> switches{"CMAKE_BUILD_TYPE", "SCFA_PGO_PROFILE"};
    for (const auto& [name, variable] : presets.variables) {
      switches.insert(variable);
    }
    for (const auto& [name, preset] : presets.byName) {
      if (const auto* const own = preset.Get("cacheVariables")) {
        for (const auto& [variable, value] : own->members) {
          const auto allowed = kOwnSwitches.find(name);
          if (switches.contains(variable) && (allowed == kOwnSwitches.end() || !allowed->second.contains(variable))) {
            wrong(
              name,
              " sets " + variable,
              "the mode decides it, and the next preset of that mode would be another",
              "Give the preset another SCFA_MODE, or change the mode in " + std::string(kModes)
            );
          }
        }
      }
      if (name.ends_with("-release") && !presets.launch.contains(name)) {
        if (presets.Value(name, "SCFA_MODE") != "RELEASE") {
          wrong(
            name,
            " is not of the mode RELEASE",
            "games for people are built with these presets, and nobody sees that one is slower than it could be",
            "Set \"SCFA_MODE\": \"RELEASE\""
          );
        }
        if (const std::string plain = name + "-plain"; presets.Value(plain, "SCFA_MODE") != "PLAIN") {
          wrong(
            name,
            " has no twin " + plain,
            "nobody could measure what the settings bring",
            "Add " + plain + " with \"SCFA_MODE\": \"PLAIN\""
          );
        }
      }
    }
    return breaches;
  }

  // ---- That the options stand in one place ----

  /** Options of the compiler or the linker outside cmake/settings, by file, with why they cannot stand there. */
  struct Elsewhere
  {
    std::regex file;
    std::regex option;
    const char* why;
  };

  const std::vector<Elsewhere>& OptionsElsewhere()
  {
    static const std::vector<Elsewhere> all = [] {
      const std::vector<std::array<const char*, 3>> rows{
        {R"(cmake/toolchains/.*)",
         R"(.*)",
         "CMake asks for the system, its libraries and the linker before the first setting"},
        {R"(cmake/deps/.*|cmake/ScfaDependencies\.cmake)",
         R"(.*)",
         "third-party code is compiled as its own project does"},
        {R"(cmake/Scfa(Compiler|Link)Cached?\.cmake)", R"(.*)", "for the cache alone: they change no code"},
        {R"(cmake/ScfaPgo(Names|Share)\.cmake)", R"(.*)", "looks what the compiler writes, and builds nothing"},
        {R"(cmake/ScfaPrecompiledHeaders\.cmake)", R"(.*)", "for the precompiled header alone: they change no code"},
        {R"(cmake/Scfa(Settings|(Apply|Check|Try)Settings)\.cmake)", R"(.*)", "reads, tries and compares the rows"},
        {R"(cmake/ScfaAddressSanitizer\.cmake)",
         R"(/WHOLEARCHIVE:.*)",
         "a library of the compiler, by its path on this computer"},
        {R"(cmake/ScfaStartOrder\.cmake)",
         R"(-Wl,-Map=.*)",
         "the linker's own list of what it did, which changes no code"},
        {R"(cmake/ScfaLock\.cmake)", R"(-w)", "a word of lockf, not of a compiler"},
        {R"(cmake/ScfaPosix(Client)?\.cmake)", R"(-Wl,--(wrap|exclude-libs)[=,].*)", "names symbols of one program"},
        {R"(cmake/ScfaPosixClient\.cmake)",
         R"(-w|-mmacosx-version-min=.*|-ffile-(prefix-map|compilation-dir)=.*)",
         "for the third-party code that is built there, by its own project"},
        {R"(cmake/ScfaPosixClient\.cmake)",
         R"(-Wall|-W(undef-prefix|error=undef-prefix).*|-Wno-nonportable-include-path)",
         "for the two libraries that read Microsoft's headers, which the strict rows stop at"},
        {R"(src/CMakeLists\.txt)", R"(-Wno-everything)", "one file reads FFmpeg's headers, which are full of warnings"},
        {R"(cmake/ScfaGates\.cmake)", R"(/EHsc)", "a program for the build alone, which reports by exceptions"},
        {R"(tests/.*)", R"(.*)", "a test names what it looks for, and nobody plays it"},
      };
      std::vector<Elsewhere> made;
      for (const auto& [file, option, why] : rows) {
        made.push_back({std::regex(file), std::regex(option), why});
      }
      return made;
    }();
    return all;
  }

  /**
   * Whether `text` is a check that runs as a script and only looks: it says so by its name and gives no target, folder
   * or project an option. It names options to find them in the finished commands or machine code. As a row there they
   * would be asked for by the very list that they have to test.
   */
  bool OnlyLooks(
    const std::string& file,
    const std::string& text
  )
  {
    static const std::regex check(R"(cmake/ScfaCheck[A-Za-z0-9]+\.cmake)");
    static const std::regex gives(
      R"(\b(target_|add_)(compile|link)_(options|definitions)\b|\badd_(executable|library|definitions)\b|\b(COMPILE|LINK)_(OPTIONS|FLAGS)\b|\bset\s*\(\s*CMAKE_\w*FLAGS)"
    );
    return std::regex_match(file, check) && !std::regex_search(text, gives);
  }

  /** Each option that a file of the build names is a row of cmake/settings, or stands in the list above. */
  Breaches OptionsInOtherPlaces(
    const Texts& texts
  )
  {
    static const std::regex options(
      R"((^|[ (";:>=])((/clang:)?-(f(no-)?[a-z][a-z0-9-]+|m[a-z][a-z0-9.-]+|O[0-3sz]|W[a-z][a-z0-9-]+|Wl,[^ ";)>]+|w)(=[^ ";)>]*)?|/(O[a-z0-9]+|G[a-zA-Z]|W[0-4X]|fp:[a-z]+|arch:[A-Z0-9]+|EH[a-z]+|OPT:[A-Z]+|opt:[a-z=0-9]+|FI[^ ";)>]+|DEBUG|permissive-?|Zc:[^ ";)>]+|volatile:[a-z]+|std:[^ ";)>]+))(?=$|[ ";)>]))"
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (
        file.starts_with("cmake/settings/") ||
        (file != "CMakeLists.txt" && !file.ends_with("/CMakeLists.txt") && file != kPresets &&
         !(file.starts_with("cmake/") && file.ends_with(".cmake"))) ||
        file.starts_with("cmake/launch/") || OnlyLooks(file, text)
      ) {
        continue;
      }
      std::istringstream lines(text);
      int number = 0;
      for (std::string line; std::getline(lines, line);) {
        ++number;
        const std::size_t first = line.find_first_not_of(' ');
        if (first == std::string::npos || line[first] == '#') {
          continue;
        }
        line = line.substr(0, line.find(" # "));
        for (std::sregex_iterator each(line.begin(), line.end(), options), end; each != end; ++each) {
          const std::string option = (*each)[2].str();
          const bool known = std::ranges::any_of(OptionsElsewhere(), [&](const Elsewhere& place) {
            return std::regex_match(file, place.file) && std::regex_match(option, place.option);
          });
          if (!known) {
            breaches.push_back(
              {file,
               number,
               option + " stands outside cmake/settings",
               "the other systems do not get it, and no check knows that it has to be there",
               "Make it a row in cmake/settings, with an answer for each system: "
               "docs/rules/every-build-setting-stands-in-cmake-settings.md"}
            );
          }
        }
      }
    }
    return breaches;
  }

  // Others build a release tag of this repository for their players with
  //   cmake --preset clang-x64-release -DSCFA_EXPECT_VERSION=<tag> -DSCFA_UI_TEXTURES=ON
  //   cmake --build --preset clang-x64-release --target scfa_main
  // on a clean Windows with LLVM, Visual Studio's libraries, ninja, pillow and numpy. They learn of a new name only
  // when their release fails, and of a setting that moved out of the preset never.
  const std::vector<Need> kCallOfOthers{
    {"cmake/ScfaBuildInfo.cmake",
     "",
     "if",
     {"SCFA_EXPECT_VERSION", "NOT"},
     "a build of a tag could not say which one it has to be"},
    {"src/CMakeLists.txt",
     "",
     "add_executable",
     {"scfa_main"},
     "whoever builds the Windows game by this name gets none"},
  };

  Breaches CallsOfOthersThatFail(
    const Texts& texts
  )
  {
    Breaches breaches = Missing(texts, kCallOfOthers);
    const Presets presets(texts);
    const std::string name = "clang-x64-release";
    const auto* const builds = presets.json.Get("buildPresets");
    const bool built = builds != nullptr && std::ranges::any_of(builds->items, [&](const auto& build) {
      return build.String("name") == name && build.String("configurePreset") == name;
    });
    if (!built || !presets.byName.contains(name)) {
      breaches.push_back(
        {kPresets,
         1,
         "no preset " + name + " to configure and to build",
         "others build a release for their players with it, and theirs fails",
         "Keep the name; a new one can inherit from it"}
      );
    }
    return breaches;
  }

  // ---- Direct virtual calls ----

  /**
   * Interfaces of Windows' and DirectX's libraries that a class of ours implements. The linker takes none of ours for
   * the only one: IUnknown and IMMNotificationClient carry __declspec(uuid), which says so, and nobody but the engine
   * implements ID3DXEffectStateManager (d3dx9effect.h gives it no uuid): D3DX only calls the one that it is given.
   */
  const std::set<std::string> kSeenAsShared{"IUnknown", "ID3DXEffectStateManager", "IMMNotificationClient"};

  Texts EngineSources()
  {
    Texts all;
    Read(all, "src", std::regex(R"(.*\.(h|hpp|hxx|inl|cc|cpp|cxx))"));
    return all;
  }

  /**
   * Lines of a source that let the compiler fuse, reorder or round otherwise, in spite of the options. ARM64 has the
   * fused operation on every processor, x64 only on newer ones: a game for Windows would show nothing.
   */
  Breaches PragmasThatChangeNumbers(
    const Texts& texts
  )
  {
    const std::string begin = R"re((#\s*pragma\s+|_Pragma\(\s*"\s*|__pragma\(\s*))re";
    const std::regex numbers(begin + R"((STDC|clang\s+fp|fp_contract|float_control|fenv_access)\b)", std::regex::icase);
    const std::regex off(
      begin + R"re((clang\s+fp\s+contract\(off\)|fp_contract\s*\(off\)|STDC\s+FP_CONTRACT\s+OFF)\s*("?\s*\)|//|$))re",
      std::regex::icase
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!text.contains("ragma")) { // most files: the expressions are slow
        continue;
      }
      for (const auto& [number, line] : Lines(text)) {
        if (line.contains("ragma") && std::regex_search(line, numbers) && !std::regex_search(line, off)) {
          breaches.push_back(
            {file,
             number,
             line,
             "it overrules -ffp-contract=off and -ffp-model=precise here, and players on ARM64 leave the others' game",
             "Take it out. Only `contract(off)` may stand in a source"}
          );
        }
      }
    }
    return breaches;
  }

  /**
   * x87 instructions that a source writes past `SCFA_X87`, and what that macro has to name. The control word may be
   * read and set by hand (`fnstcw`, `fldcw`): that computes nothing. Assembly without x87, as the call bridges in
   * src/lua/LuaObjectClasses.inl, is none of this rule's business.
   */
  Breaches X87PastTheMacro(
    const Texts& texts
  )
  {
    const std::string macro = "src/legacy/math/X87Block.h";
    static const std::regex statement(R"re(\b(__asm__|__asm|_asm|asm)\b)re");
    static const std::regex x87(
      R"re(\bf(?!n?stcw|ldcw)(i?(add|sub|mul|div)|ild|ist|ld(1|[slt]|pi|l2[et]|l[gn]2|z)?|stp?|sqrt|sin|cos|p?tan|patan|yl2x|2xm1|scale|)re"
      R"re(rndint|prem|xtract|xch|chs|abs|u?com|cmov|bld|bstp)[a-z0-9]*\b)re"
    );
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (file == macro || !text.contains("asm")) { // most files: the expressions are slow
        continue;
      }
      for (std::sregex_iterator each(text.begin(), text.end(), statement), end; each != end; ++each) {
        // The statement: from the word to the end of its brackets, or of its line.
        const std::size_t begin = static_cast<std::size_t>(each->position());
        std::size_t at = text.find_first_not_of(" \t\n", begin + static_cast<std::size_t>(each->length()));
        for (const std::string_view word : {"__volatile__", "volatile", "goto", "inline"}) {
          if (at != std::string::npos && std::string_view(text).substr(at).starts_with(word)) {
            at = text.find_first_not_of(" \t\n", at + word.size());
          }
        }
        const bool brackets = at != std::string::npos && (text[at] == '(' || text[at] == '{');
        if (!brackets && (each->str() == "asm" || each->str() == "__asm__")) {
          continue; // only MSVC's word takes an instruction without them
        }
        std::size_t stop = text.find('\n', begin);
        if (brackets) {
          int depth = 0;
          for (stop = at; stop < text.size(); ++stop) {
            depth += text[stop] == '(' || text[stop] == '{' ? 1 : text[stop] == ')' || text[stop] == '}' ? -1 : 0;
            if (depth == 0) {
              break;
            }
          }
        }
        const std::string code = text.substr(begin, stop == std::string::npos ? stop : stop - begin);
        if (std::smatch found; std::regex_search(code, found, x87)) {
          breaches.push_back(
            {file,
             1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(begin), '\n')),
             found.str(),
             "ThinLTO inlines this block, a value of the caller stays in an SSE register over it, and Rosetta computes "
             "with a wrong one: the 32-bit game on a Mac leaves the others' simulation",
             "Write it with SCFA_X87 (src/legacy/math/X87Block.h), which tells the compiler to keep nothing there"}
          );
        }
      }
    }
    if (const auto block = texts.find(macro); block != texts.end()) {
      const std::size_t code = block->second.find("#define SCFA_X87(");
      for (const std::string name : {"xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "memory"}) {
        if (code == std::string::npos || block->second.find('"' + name + '"', code) == std::string::npos) {
          breaches.push_back(
            {macro,
             0,
             name,
             "SCFA_X87 does not name it as overwritten, so the compiler may keep a value of the caller there",
             "Put it back into the last list of SCFA_X87"}
          );
        }
      }
    }
    return breaches;
  }

  /** Classes of ours with a base I<Name> that the engine does not declare: it is a library's interface. */
  Breaches SharedInterfaces(
    const Texts& texts
  )
  {
    const auto isName = [](const char c) {
      return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
    };
    const auto nameAt = [&](const std::string& text, std::size_t at) {
      const std::size_t from = at;
      while (at < text.size() && isName(text[at])) {
        ++at;
      }
      return text.substr(from, at - from);
    };
    std::set<std::string> ours;
    for (const auto& [file, text] : texts) {
      for (const std::string word : {"class ", "struct "}) {
        for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
          std::size_t name = at + word.size();
          if (text.compare(name, 2, "[[") == 0) { // an attribute, such as clang::lto_visibility_public
            name = std::min(text.find("]] ", name), text.size() - 3) + 3;
          }
          ours.insert(nameAt(text, name));
        }
      }
    }
    Breaches breaches;
    const auto ofLibrary = [&](std::string base) {
      base.erase(base.find_last_not_of(" \n\r\t") + 1);
      std::size_t name = base.size();
      while (name > 0 && isName(base[name - 1])) {
        --name;
      }
      base.erase(0, name);
      const bool isInterface =
        base.size() > 2 && base[0] == 'I' && std::isupper(static_cast<unsigned char>(base[1])) != 0;
      return isInterface && !ours.contains(base) && !kSeenAsShared.contains(base) ? base : std::string();
    };
    // Reads the head of a class from behind its first word: attributes, the name, then the bases behind a colon.
    const auto look = [&](const std::string& file, const std::string& text, const std::size_t from) {
      int depth = 0;
      std::size_t base = 0; // where the one being read begins, once the colon is there
      for (std::size_t at = from; at < text.size(); ++at) {
        const char c = text[at];
        if (c == '(' || c == '[' || c == '<') {
          ++depth;
        } else if (c == ')' || c == ']' || c == '>') {
          if (--depth < 0) { // it was a parameter of a template or of a function
            return;
          }
        } else if (c == ';' || c == '}') {
          return;
        } else if (depth > 0) {
          continue;
        } else if (text.compare(at, 2, "::") == 0) {
          ++at;
        } else if (c == ':' && base == 0) {
          base = at + 1;
        } else if (c == '{' || c == ',') {
          if (base == 0) {
            return;
          }
          if (const std::string name = ofLibrary(text.substr(base, at - base)); !name.empty()) {
            breaches.push_back(
              {file,
               LineAt(text, from),
               "a class of the engine implements " + name + ", which a library declares",
               "with ThinLTO the linker may take it for the only one, and a call to an object of the library runs it",
               "When the interface has __declspec(uuid), add it to kSeenAsShared. Else declare it "
               "[[clang::lto_visibility_public]]"}
            );
          }
          if (c == '{') {
            return;
          }
          base = at + 1;
        }
      }
    };
    for (const auto& [file, text] : texts) {
      for (const std::string word : {"class ", "struct "}) {
        for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
          look(file, text, at + word.size());
        }
      }
    }
    return breaches;
  }

  /** The brace that opens the class or function around `from`; npos when there is none. */
  std::size_t BraceAround(
    const std::string& text,
    std::size_t from
  )
  {
    for (int depth = 0; from != 0 && depth != 1;) {
      from = text.find_last_of("{}", from - 1);
      if (from == std::string::npos) {
        break;
      }
      depth += text[from] == '{' ? 1 : -1;
    }
    return from;
  }

  /** Every name behind the colon of a class: what some class of the engine implements or extends. */
  std::set<std::string> Implemented(
    const Texts& texts
  )
  {
    std::set<std::string> names;
    for (const auto& [file, text] : texts) {
      for (const std::string word : {"class ", "struct "}) {
        for (std::size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1)) {
          std::size_t colon = text.find_first_of(":;{}", at);
          while (colon != std::string::npos && text.compare(colon, 2, "::") == 0) {
            colon = text.find_first_of(":;{}", colon + 2);
          }
          if (colon == std::string::npos || text[colon] != ':') {
            continue;
          }
          std::string name;
          for (std::size_t c = colon + 1; c < text.size() && !std::string_view(";{}").contains(text[c]); ++c) {
            if (std::isalnum(static_cast<unsigned char>(text[c])) != 0 || text[c] == '_') {
              name += text[c];
            } else if (!name.empty()) {
              names.insert(std::exchange(name, {}));
            }
          }
          names.insert(name);
        }
      }
    }
    // `using A = B<int>;`: who implements A implements B.
    static const std::regex alias(R"(\busing\s+(\w+)\s*=\s*([\w:]+))");
    for (const auto& [file, text] : texts) {
      for (std::size_t at = text.find("using "); at != std::string::npos; at = text.find("using ", at + 1)) {
        const std::string line = text.substr(at, text.find(';', at) - at);
        std::smatch match;
        if (std::regex_search(line, match, alias) && names.contains(match[1].str())) {
          const std::string of = match[2].str();
          names.insert(of.substr(of.rfind(':') + 1));
        }
      }
    }
    return names;
  }

  /**
   * An interface that no class of the engine implements: when it has objects, they come from outside, such as Steam's.
   * The first class of ours that implements it, a wrapper for example, would get the calls for the library's object. An
   * interface that comes together with its wrapper is not seen here; the rule below sees one of the system.
   */
  Breaches OutsideInterfacesNotMarked(
    const Texts& texts
  )
  {
    // A made-up class of CAiReconDBImplTypeInfo.cpp, through which an object of the engine is deleted.
    static const std::set<std::string> kNotOfALibrary{"DeleteWithFlagSlot0"};
    const std::set<std::string> implemented = Implemented(texts);
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      std::set<std::size_t> seen;
      for (std::size_t at = text.find("= 0;"); at != std::string::npos; at = text.find("= 0;", at + 1)) {
        const std::size_t from = text.find_last_of(";{}", at) + 1;
        if (!text.substr(from, at - from).contains("virtual ")) {
          continue;
        }
        const std::size_t body = BraceAround(text, from);
        if (body == std::string::npos || !seen.insert(body).second) {
          continue;
        }
        const std::size_t head = text.find_last_of(";{}", body - 1) + 1;
        const std::string before = text.substr(head, body - head); // a comment above the class too
        const std::size_t begin = std::max(before.rfind("class ") + 1, before.rfind("struct ") + 1);
        if (begin == 0) {
          continue;
        }
        const std::string all = before.substr(begin - 1);
        if (all.contains("lto_visibility_public") || all.contains("__declspec(uuid")) {
          continue;
        }
        // The last word before the bases: attributes and macros stand in front of the name, and `final` behind it.
        std::size_t end = all.find(':');
        while (end != std::string::npos && all.compare(end, 2, "::") == 0) {
          end = all.find(':', end + 2);
        }
        std::string name;
        std::istringstream words(all.substr(0, end));
        for (std::string word; words >> word;) {
          if (word != "final") {
            name = word.substr(word.rfind(':') + 1);
          }
        }
        if (implemented.contains(name) || kNotOfALibrary.contains(name)) {
          continue;
        }
        breaches.push_back(
          {file,
           LineAt(text, body),
           "no class of the engine implements " + name + ", so an object of it comes from outside",
           "with ThinLTO the first class of ours that implements it gets the calls for the library's object",
           "Declare it [[clang::lto_visibility_public]] (docs/reference/SWITCHES.md, \"What a released game is built "
           "with\"), or "
           "delete it when nothing uses it"}
        );
      }
    }
    return breaches;
  }

  /**
   * An interface that the engine declares itself, and that a system library implements: its functions have the calling
   * convention of the system. The linker sees the engine's classes alone, and sends a call for the library's object to
   * them.
   */
  Breaches LibrariesInterfacesNotMarked(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      std::set<std::size_t> seen;
      for (const std::string convention : {"__stdcall", "STDMETHODCALLTYPE", "WINAPI"}) {
        for (std::size_t at = text.find(convention); at != std::string::npos; at = text.find(convention, at + 1)) {
          const std::size_t from = text.find_last_of(";{}", at) + 1;
          const std::string function = text.substr(from, text.find(';', at) - from);
          if (!function.contains("virtual ") || !function.contains("= 0")) {
            continue;
          }
          const std::size_t body = BraceAround(text, from);
          if (body == std::string::npos || !seen.insert(body).second) {
            continue;
          }
          const std::size_t head = text.find_last_of(";{}", body - 1) + 1;
          std::string name = text.substr(head, body - head);
          name.erase(name.find_last_not_of(" \n") + 1);
          if (name.contains("lto_visibility_public") || name.contains("__declspec(uuid")) {
            continue;
          }
          breaches.push_back(
            {file,
             LineAt(text, head + name.rfind('\n') + 1),
             "an interface of a system library has no mark:" + name.substr(name.rfind('\n') + 1),
             "with ThinLTO a call to the library's object can run the function of an engine class that wraps it",
             "Declare it [[clang::lto_visibility_public]] (docs/reference/SWITCHES.md, \"What a released game is built "
             "with\")"}
          );
        }
      }
    }
    return breaches;
  }

  /**
   * A texture that is taken for another class than it has. A map's textures are RD3DTextureResource, those that the
   * engine draws are CD3DDynamicTextureSheet. Without direct calls the class table still found the right function.
   */
  Breaches TexturesTakenForAnotherClass(
    const Texts& texts
  )
  {
    static const std::regex cast(
      R"((static|reinterpret)(_pointer)?_cast<[^<>]*\b(CD3DDynamicTextureSheet|RD3DTextureResource)\b[^<>]*>)"
    );
    // The first two get it from the resource manager by its own type, whose factory makes no other class; the third is
    // for masks, which `Finalize` has replaced by dynamic ones.
    static const std::map<std::string, std::size_t> right{
      {"src/moho/render/d3d/CD3DDeviceResources.cpp", 1},
      {"src/moho/render/UnitReadAhead.cpp", 1},
      {"src/moho/terrain/CWldTerrainRes.cpp", 1}
    };
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!text.contains("CD3DDynamicTextureSheet") && !text.contains("RD3DTextureResource")) {
        continue; // most files: the expression is slow
      }
      const auto known = right.find(file);
      std::size_t left = known == right.end() ? 0 : known->second;
      for (std::sregex_iterator it(text.begin(), text.end(), cast), end; it != end; ++it) {
        if (left != 0) {
          --left;
          continue;
        }
        breaches.push_back(
          {file,
           LineAt(text, static_cast<std::size_t>(it->position())),
           "a texture is cast: " + it->str(),
           "when it has the other class, a direct call runs that class's function, and the game crashes as a map loads",
           "Take ID3DTextureSheet, which both are. If the texture always has this class, count the cast here"}
        );
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    NothingThatMakesTheGameFastIsLeftOut
  )
  {
    ExpectKept([](const Texts& texts) {
      return Missing(texts, kNeeds);
    });
    ExpectEveryWordCounts(kNeeds);
  }

  /**
   * The reasons why a system goes without an optimization that are no fault: the tool or the system does not have it,
   * does it by itself, or somebody still has to record it. A new one is a decision of a reviewer.
   */
  const std::set<std::string> kNoFault{
    "a call there would load an address first",
    "a class is hidden there unless it is exported",
    "Apple's linker does it by itself",
    "it computes on the x87 unit",
    "it has a profile of its own",
    "it is for ARM64 only",
    "it warns about LLVM's library that writes the counts, stripped like the C++ one, and a warning stops the link",
    "lld-link sees it in the objects",
    "only Android's programs for the checks have a static C library",
    "only emulators run it",
    "part of -O3",
    "the compiler does it for ELF programs only",
    "the interpreter is one large function there",
    "the next row, a Debug build links with /INCREMENTAL, which excludes it",
    "the profile is its own",
    "the row before does it",
  };

  /** An optimization that is left out for another reason than those, without the issue of the fault behind it. */
  Breaches FaultsWithoutAnIssue(
    const Texts& texts
  )
  {
    static const std::regex cell(R"re(([A-Z][A-Z0-9+]*)\s+"-- ([^"]*)")re");
    static const std::regex link(R"re( \([^()]*\)$)re");
    static const std::regex issue(R"re(https://github\.com/Draiget/scfa-re/issues/\d+)re");
    Breaches breaches;
    for (const std::string file : {"cmake/settings/fast.cmake", "cmake/settings/released.cmake"}) {
      const auto found = texts.find(file);
      if (found == texts.end()) {
        breaches.push_back(
          {file, 1, "it is not there", "nobody would see what a game lacks", "Name the new file here"}
        );
        continue;
      }
      const std::string& text = found->second;
      for (std::sregex_iterator it(text.begin(), text.end(), cell), end; it != end; ++it) {
        const std::string reason = (*it)[2].str();
        if (std::regex_search(reason, issue) || kNoFault.contains(std::regex_replace(reason, link, ""))) {
          continue;
        }
        breaches.push_back(
          {file,
           LineAt(text, static_cast<std::size_t>(it->position())),
           (*it)[1].str() + " goes without an optimization because \"" + reason + "\", and no issue is named",
           "a fault that is only switched off stays in the code, and its players keep the slower game "
           "(docs/rules/every-gain-stays-and-the-cause-is-cured.md)",
           "Find the function and cure it there. Until then link the issue in the reason. If it is no fault, add it to "
           "kNoFault"}
        );
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    AGainLeftOutForAFaultHasItsIssue
  )
  {
    ExpectKept(FaultsWithoutAnIssue);
  }

  TEST(
    OptimizeRules,
    AGainLeftOutForAFaultHasItsIssue_FindsOneWithout
  )
  {
    const std::string released = "cmake/settings/released.cmake";
    const std::string fast = "cmake/settings/fast.cmake";
    const auto finds = [](const std::string& file, const std::string& from, const std::string& to) {
      ExpectFound(FaultsWithoutAnIssue, Planted(Checkout(), file, from, to), file, "no issue is named");
    };
    const std::string profile = "scfa_released(PROFILE \"optimized for what recorded games ran\"\n";
    finds(released, profile, profile + "  WINDOWS+X86 \"-- recorded games go out of step\"\n");
    finds(released, profile, profile + "  WINDOWS+X86 \"-- it crashes (docs/reference/SWITCHES.md)\"\n");
    finds(
      released,
      "THINLTO \"optimized across files\"\n",
      "THINLTO \"optimized across files\"\n  WINDOWS+X86 \"-- a fault\"\n"
    );
    finds(fast, "  WINDOWS -flto=thin\n", "  WINDOWS+X86 \"-- other results\"\n  WINDOWS -flto=thin\n");
    const Texts named = Planted(
      Checkout(),
      released,
      profile,
      profile + "  WINDOWS+X86 \"-- its games go out of step (https://github.com/Draiget/scfa-re/issues/1)\"\n"
    );
    EXPECT_TRUE(FaultsWithoutAnIssue(named).empty());
  }

  /** Pairs of a system and a processor that people get, though nobody has played the recorded games with them. */
  Breaches PairsThatNobodyPlayed(
    const Texts& texts
  )
  {
    Breaches breaches;
    const std::string file = "cmake/settings/released.cmake";
    for (const Command& command : ReadCMake(file, texts.at(file))) {
      if (command.name != "scfa_played") {
        continue;
      }
      for (std::size_t word = 1; word + 1 < command.words.size(); word += 2) {
        if (command.At(word + 1).contains("GAP")) {
          breaches.push_back(
            {file,
             command.line,
             command.At(word) + " with " + command.At(0) + ": no three recorded games came out equal yet",
             "its players would leave the others' game. It builds, but no release publishes it",
             "Play the core replays of docs/development/PR_REPLAY_CHECK.md with this very game, first one with a "
             "changed order, "
             "which has to fail. Then name them in place of GAP, and never one that was not played"}
          );
        }
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    EachReleasedPairWasPlayed
  )
  {
    ExpectKept(PairsThatNobodyPlayed);
  }

  TEST(
    OptimizeRules,
    EachReleasedPairWasPlayed_FindsAGap
  )
  {
    const std::string file = "cmake/settings/released.cmake";
    const std::string games = "scfa_played(THINLTO\n  LINUX+X64 \"1 2 3 (https://example.org/x)\"\n  WINDOWS+X86 ";
    ExpectFound(PairsThatNobodyPlayed, {{file, games + "\"GAP (https://example.org/x)\")\n"}}, file, "WINDOWS+X86");
    EXPECT_TRUE(PairsThatNobodyPlayed({{file, games + "\"4 5 6 (https://example.org/x)\")\n"}}).empty());
  }

  /** On Android SCFA_PLATFORM_LINUX is on as well: a condition says whether that system is meant too. */
  Breaches LinuxThatForgetsAndroid(
    const Texts& texts
  )
  {
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (file == "cmake/ScfaPlatform.cmake" || (!file.ends_with(".cmake") && !file.ends_with("CMakeLists.txt"))) {
        continue;
      }
      for (std::size_t at = text.find("SCFA_PLATFORM_LINUX"); at != std::string::npos;
           at = text.find("SCFA_PLATFORM_LINUX", at + 1)) {
        const std::size_t from = text.rfind('\n', at) + 1;
        const std::string line = text.substr(from, text.find('\n', at) - from);
        const std::size_t first = line.find_first_not_of(' ');
        if (line[first] == '#' || !line.contains("if(") || line.contains("ANDROID") || line.contains("# Android too")) {
          continue;
        }
        breaches.push_back(
          {file,
           LineAt(text, at),
           "a condition on Linux does not say whether Android is meant",
           "SCFA_PLATFORM_LINUX is on there too, and what is of the host, as its libc++, ends up in the app",
           "Add AND NOT SCFA_PLATFORM_ANDROID, or `# Android too` behind it"}
        );
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    LinuxSaysWhetherAndroidIsMeant
  )
  {
    ExpectKept(LinuxThatForgetsAndroid);
    const char* const posix = "cmake/ScfaPosix.cmake";
    ExpectFound(
      LinuxThatForgetsAndroid, Planted(Checkout(), posix, "", "if(SCFA_PLATFORM_LINUX)\nendif()\n"), posix, "Android"
    );
  }

  TEST(
    OptimizeRules,
    EachPresetStopsAtAWarningOfCMake
  )
  {
    ExpectKept(PresetsThatPassWarningsOfCMake);
    const std::string errors = R"("errors": { "dev": true, "deprecated": true })";
    ExpectFound(
      PresetsThatPassWarningsOfCMake,
      Planted(Checkout(), kPresets, errors, R"("errors": { "dev": true })"),
      kPresets,
      "(deprecated)"
    );
    ExpectFound(
      PresetsThatPassWarningsOfCMake,
      Planted(Checkout(), kPresets, errors, R"("errors": { "deprecated": true })"),
      kPresets,
      "(dev)"
    );
  }

  TEST(
    OptimizeRules,
    ThePresetsNameAModeAndNoSwitch
  )
  {
    ExpectKept(PresetsThatDecideAlone);
    const auto plant = [](const std::string& from, const std::string& to, const char* part) {
      ExpectFound(PresetsThatDecideAlone, Planted(Checkout(), kPresets, from, to), kPresets, part);
    };
    plant("\"SCFA_MODE\": \"RELEASE\"", "\"SCFA_MODE\": \"TEST\"", "is not of the mode RELEASE");
    plant("\"SCFA_MODE\": \"RELEASE\"", "\"SCFA_MODE\": \"RELEASE\", \"SCFA_THINLTO\": \"OFF\"", "sets SCFA_THINLTO");
    plant(
      "\"SCFA_MODE\": \"RELEASE\"",
      "\"SCFA_MODE\": \"RELEASE\", \"CMAKE_BUILD_TYPE\": \"Debug\"",
      "sets CMAKE_BUILD_TYPE"
    );
    plant("\"macos-clang-arm64-release-plain\"", "\"macos-plain\"", "macos-clang-arm64-release has no twin");
  }

  TEST(
    OptimizeRules,
    TheOptionsStandInOnePlace
  )
  {
    Texts texts = Checkout();
    const Breaches breaches = OptionsInOtherPlaces(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    const char* const engine = "src/CMakeLists.txt";
    for (const std::string option :
         {"-O2", "/clang:-ffast-math", "/fp:fast", "-march=native", "-Wl,--icf=all", "/OPT:NOICF"}) {
      Texts planted = texts;
      planted[engine] += "target_compile_options(scfa_engine PRIVATE " + option + ")\n";
      ExpectFound(OptionsInOtherPlaces, planted, engine, option);
    }
    // A check that looks for an option names it. One that gives an option is no such check, whatever its name.
    const char* const check = "cmake/ScfaCheckX87Commands.cmake";
    ASSERT_TRUE(OnlyLooks(check, texts.at(check)));
    for (const char* const line :
         {"target_compile_options(scfa_sim PRIVATE -O2)\n",
          "add_link_options(-O2)\n",
          "set_property(SOURCE a.cpp PROPERTY COMPILE_OPTIONS -O2)\n",
          "set(CMAKE_CXX_FLAGS -O2)\n"}) {
      Texts planted = texts;
      planted[check] += line;
      ExpectFound(OptionsInOtherPlaces, planted, check, "-O2");
    }
  }

  // The script plants a missing answer, two that are as good as each other and an unknown value in each dimension.
  TEST(
    OptimizeRules,
    TheRowsOfTheSettingsAnswerForEachSystem
  )
  {
    const std::string said = Prints("-P \"" + (kSource / kCheck).string() + "\"");
    EXPECT_NE(said.find("cmake/settings is right"), std::string::npos) << said;
  }

  /** Each profile in cmake/pgo without the file that says what the compiler found in it when it was recorded. */
  Breaches ProfilesNobodyCanCompare(
    const Texts& texts
  )
  {
    static const std::regex source(R"((^|\n)[1-9][0-9]* src/\S+\.cpp\n)");
    Breaches breaches;
    for (const auto& [file, text] : texts) {
      if (!file.ends_with(".profdata")) {
        continue;
      }
      const std::string beside = file.substr(0, file.rfind('.')) + ".matches";
      const auto matches = texts.find(beside);
      if (matches == texts.end() || !std::regex_search(matches->second, source)) {
        breaches.push_back(
          {file,
           1,
           "no source with its functions in " + beside,
           "nothing tells when a profile fits the code no longer, and no game can be released with this one",
           "Add the files that `scfa profile` and `profile --store` write together"}
        );
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    EachStoredProfileCanBeCompared
  )
  {
    Texts texts;
    Read(texts, "cmake/pgo");
    const Breaches breaches = ProfilesNobodyCanCompare(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    const std::string profile = "cmake/pgo/headless-linux-x64.profdata";
    const std::string beside = "cmake/pgo/headless-linux-x64.matches";
    texts[beside] = "# Recorded\n";
    ExpectFound(ProfilesNobodyCanCompare, texts, profile, beside);
    texts.erase(beside);
    ExpectFound(ProfilesNobodyCanCompare, texts, profile, beside);
  }

  constexpr const char* kKnownFaults = "cmake/settings/memory-ignored.txt";
  constexpr const char* kPassesOver = "-fsanitize-ignorelist=<source>/cmake/settings/memory-ignored.txt";

  /**
   * What AddressSanitizer passes over without an issue that says why, or with a wider entry than one object, and each
   * build but that of the memory tests that takes the list.
   */
  Breaches FaultsPassedOverUnsaid(
    const Texts& texts
  )
  {
    static const std::regex entry(R"(global:[A-Za-z0-9_]+=init)");
    static const std::regex issue(R"(https://github\.com/Draiget/scfa-re/issues/[0-9]+$)");
    Breaches breaches;
    bool said = false; // by the comment right above
    for (const auto& [line, text] : Lines(texts.at(kKnownFaults))) {
      if (text.starts_with('#')) {
        said = said || std::regex_search(text, issue);
        continue;
      }
      if (!text.empty() && (!said || !std::regex_match(text, entry))) {
        breaches.push_back(
          {kKnownFaults,
           line,
           text + (said ? " is more than the start of one object" : " has no issue above it"),
           "a fault that nobody is told about stays, and `scfa test memory` says that all is well",
           "Name one object, `global:<its mangled name>=init`, and above it the open issue that cures it"}
        );
      }
      said = false;
    }
    int rows = 0;
    for (const Command& command :
         CommandsOf(texts, R"((cmake|src|tests)/.*(\.cmake|CMakeLists\.txt)|CMakeLists\.txt)")) {
      const std::string words = Line(command);
      const bool row = command.name == "scfa_setting" && words.contains(" FOR everything WHEN ASAN ");
      if (words.contains("-fsanitize-ignorelist") || words.contains("-fsanitize-blacklist")) {
        rows += row && words.contains(kPassesOver) ? 1 : 100;
      }
      if (command.name == "scfa_mode" && words.contains(" ASAN") && command.At(0) != "MEMORY") {
        breaches.push_back(
          {command.file,
           command.line,
           "the mode " + command.At(0) + " has ASAN",
           "with it comes the list of the faults that are passed over",
           "Leave ASAN to the mode MEMORY, in which only tests are built"}
        );
      }
    }
    if (rows != 1) {
      breaches.push_back(
        {"cmake/settings/diagnose.cmake",
         1,
         "not one row with -fsanitize-ignorelist, WHEN ASAN",
         "a released game could be built with it, or the memory tests with another list",
         "Keep the one row, and add a known fault to " + std::string(kKnownFaults)}
      );
    }
    const std::string& presets = texts.at(kPresets);
    for (const std::string name : {"linux-x64-memory", "linux-arm64-memory"}) {
      const std::size_t at = presets.rfind("\"configurePreset\": \"" + name + "\"");
      const std::string preset = at == std::string::npos ? "" : presets.substr(at, presets.find("\n    }", at) - at);
      if (!preset.contains("check_initialization_order=1")) {
        breaches.push_back(
          {kPresets,
           1,
           name + " has no check_initialization_order=1",
           "nobody would see an object that is used before its constructor has run",
           "Put it back into its ASAN_OPTIONS"}
        );
      }
    }
    return breaches;
  }

  /** On macOS ThreadSanitizer looks at the order of locks and speaks of it only with both of these options. */
  constexpr std::array kLockOrderOptions = {"detect_deadlocks=1", "ignore_noninstrumented_modules=0"};

  Breaches LockOrderUnsaid(
    const Texts& texts
  )
  {
    const std::string& presets = texts.at(kPresets);
    const std::size_t races = presets.rfind("\"configurePreset\": \"macos-arm64-races\"");
    const std::string preset =
      races == std::string::npos ? "" : presets.substr(races, presets.find("\n    }", races) - races);
    std::smatch found;
    static const std::regex value(R"rx("TSAN_OPTIONS": "([^"]*)")rx");
    std::string options = ":" + (std::regex_search(preset, found, value) ? found[1].str() : "") + ":";
    std::ranges::replace_if(options, [](const char sign) {
      return sign == ' ' || sign == ',';
    }, ':'); // the runtime takes each
    Breaches breaches;
    for (const std::string option : kLockOrderOptions) {
      const std::size_t last = options.rfind(":" + option.substr(0, option.find('=') + 1)); // which decides
      if (last == std::string::npos || options.compare(last, option.size() + 2, ":" + option + ":") != 0) {
        breaches.push_back(
          {kPresets,
           1,
           "macos-arm64-races has no " + option,
           "two locks taken in both orders stop the game one day, and `scfa test races` stays silent about them on "
           "macOS",
           "Put it back into its TSAN_OPTIONS; tests/platform/LockOrderTests.cpp shows what it does"}
        );
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    LocksInTheWrongOrderAreReportedOnMacOs
  )
  {
    const Texts texts = Checkout();
    const Breaches breaches = LockOrderUnsaid(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    for (const std::string option : kLockOrderOptions) {
      Texts planted = texts;
      std::string& presets = planted[kPresets];
      presets = std::regex_replace(presets, std::regex(option), "");
      ExpectFound(LockOrderUnsaid, planted, kPresets, "macos-arm64-races has no " + option);
      presets = std::regex_replace(texts.at(kPresets), std::regex(option), option + "0"); // =10, =00
      ExpectFound(LockOrderUnsaid, planted, kPresets, "macos-arm64-races has no " + option);
      const std::string name = option.substr(0, option.find('=') + 1);
      presets = std::regex_replace(texts.at(kPresets), std::regex(option), option + " " + name + "7"); // which decides
      ExpectFound(LockOrderUnsaid, planted, kPresets, "macos-arm64-races has no " + option);
    }
  }

  TEST(
    OptimizeRules,
    TheMemoryTestsPassOverNothingUnsaid
  )
  {
    const Texts texts = Checkout();
    const Breaches breaches = FaultsPassedOverUnsaid(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    const auto plant = [&](const std::string& file, const std::string& text, const std::string& what) {
      Texts planted = texts;
      planted[file] += text;
      ExpectFound(FaultsPassedOverUnsaid, planted, file, what);
    };
    plant(kKnownFaults, "global:_ZN4moho1aE=init\n", "has no issue above it");
    plant(kKnownFaults, "\n# Later.\nglobal:_ZN4moho1aE=init\n", "has no issue above it");
    for (const std::string wide : {"global:*=init", "global:_ZN4moho1aE", "src:*", "fun:main"}) {
      plant(kKnownFaults, "# https://github.com/Draiget/scfa-re/issues/900\n" + wide + "\n", "more than the start");
    }
    const std::string row =
      std::string("scfa_setting(more compile \"x\" FOR everything WHEN OPTIMIZED LINUX ") + kPassesOver + ")\n";
    plant("cmake/settings/diagnose.cmake", row, "not one row");
    plant("cmake/settings/modes.cmake", "scfa_mode(PEOPLE Release \"x\" RELEASED ASAN)\n", "the mode PEOPLE has ASAN");
    for (const std::string name : {"linux-x64-memory", "linux-arm64-memory"}) {
      Texts blind = texts;
      std::string& presets = blind[kPresets];
      const std::string look = "check_initialization_order=1";
      const std::size_t preset = presets.rfind("\"configurePreset\": \"" + name + "\"");
      presets.replace(presets.find(look, preset), look.size(), "check_initialization_order=0");
      ExpectFound(FaultsPassedOverUnsaid, blind, kPresets, name + " has no " + look);
    }
  }

  constexpr const char* kEngineBlocks = "/DSCFA_BLOCKS_FROM_MALLOC";

  /**
   * What would let `test memory` pass on Windows without a look at the engine's own blocks, or give another build the
   * allocator of that one.
   */
  Breaches EngineBlocksNobodyWatches(
    const Texts& texts
  )
  {
    int rows = 0;
    for (const Command& command :
         CommandsOf(texts, R"((cmake|src|tests)/.*(\.cmake|CMakeLists\.txt)|CMakeLists\.txt)")) {
      const std::string words = Line(command);
      if (!words.contains("SCFA_BLOCKS_FROM_MALLOC")) {
        continue;
      }
      const bool row = command.name == "scfa_setting" && command.file == "cmake/settings/diagnose.cmake" &&
        words.contains(" FOR engine WHEN ASAN WINDOWS " + std::string(kEngineBlocks) + " LINUX ");
      rows += row ? 1 : 100;
    }
    Breaches breaches;
    if (rows != 1 || texts.at(kPresets).contains("SCFA_BLOCKS_FROM_MALLOC")) {
      breaches.push_back(
        {"cmake/settings/diagnose.cmake",
         1,
         "not one row with " + std::string(kEngineBlocks) + ", for the engine, WHEN ASAN, on Windows",
         "`scfa test memory` would pass there whatever the engine does with its blocks, or people would play "
         "with another allocator than the one that is tested",
         "Keep the one row engine-blocks"}
      );
    }
    return breaches;
  }

  constexpr const char* kReturnedOff = "-fsanitize-address-use-after-return=never";
  constexpr const char* kReturnedOn = "detect_stack_use_after_return=1";

  /**
   * What would let `test memory` report sound exceptions on Windows, or no longer look for a local that is used after
   * its function has returned where the compiler can.
   */
  Breaches ReturnedLocalsMisjudged(
    const Texts& texts
  )
  {
    int rows = 0;
    for (const Command& command :
         CommandsOf(texts, R"((cmake|src|tests)/.*(\.cmake|CMakeLists\.txt)|CMakeLists\.txt)")) {
      const std::string words = Line(command);
      if (!words.contains("fsanitize-address-use-after-return")) {
        continue;
      }
      const bool row = command.name == "scfa_setting" && command.file == "cmake/settings/diagnose.cmake" &&
        words.contains(" FOR everything WHEN ASAN WINDOWS " + std::string(kReturnedOff) + " LINUX --");
      rows += row ? 1 : 100;
    }
    Breaches breaches;
    if (rows != 1) {
      breaches.push_back(
        {"cmake/settings/diagnose.cmake",
         1,
         "not one row with " + std::string(kReturnedOff) + ", WHEN ASAN, on Windows alone",
         "`scfa test memory` would report sound exceptions on Windows and crash at others, or no system would look for "
         "a local that is used after its function has returned",
         "Keep the one row address-returned until LLVM has solved what its comment names"}
      );
    }
    const std::string& presets = texts.at(kPresets);
    for (const auto& [name, looks] : std::initializer_list<std::pair<std::string, bool>>{
           {"windows-x64-memory", false},
           {"macos-arm64-memory", true},
           {"linux-x64-memory", true},
           {"linux-arm64-memory", true}
         }) {
      const std::size_t at = presets.rfind("\"configurePreset\": \"" + name + "\"");
      const std::string preset = at == std::string::npos ? "" : presets.substr(at, presets.find("\n    }", at) - at);
      if (preset.empty() || preset.contains(kReturnedOn) != looks) {
        breaches.push_back(
          {kPresets,
           1,
           name + (looks ? " has no " : " has ") + kReturnedOn,
           looks ? "nobody would see a local that is used after its function has returned"
                 : "the code for it is left out on Windows, so the preset would promise what is not looked for",
           looks ? "Put it back into its ASAN_OPTIONS" : "Take it out together with the row address-returned only"}
        );
      }
    }
    return breaches;
  }

  /** What gives the linker the runtime of AddressSanitizer on Windows in an order in which no program links. */
  Breaches RuntimeInTheWrongPlace(
    const Texts& texts
  )
  {
    constexpr const char* kRuntime = "cmake/ScfaAddressSanitizer.cmake";
    std::string all;
    for (const Command& command : ReadCMake(kRuntime, texts.at(kRuntime))) {
      all += command.name + "(" + Line(command) + ")\n";
    }
    Breaches breaches;
    for (const char* const need :
         {"foreach(rule IN ITEMS LINK_EXECUTABLE CREATE_SHARED_LIBRARY CREATE_SHARED_MODULE)\n"
          "foreach(language IN ITEMS C CXX)\nstring(REPLACE <OBJECTS> ",
          "/WHOLEARCHIVE:${_scfa_asan_thunk}\\\" <OBJECTS> CMAKE_${language}_${rule} ${CMAKE_${language}_${rule}})",
          "\nadd_link_options(${_scfa_asan_import})\n"}) {
      if (!all.contains(need)) {
        breaches.push_back(
          {kRuntime,
           1,
           std::string("no longer ") + need,
           "the linker takes malloc from libucrt.lib, or operator new from the runtime, and then finds a second one: "
           "duplicate symbol",
           "Keep malloc before the objects in the rules of the linker, and the import library in add_link_options"}
        );
      }
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    TheMemoryRuntimeHasItsPlaces
  )
  {
    const Texts texts = Checkout();
    const Breaches breaches = RuntimeInTheWrongPlace(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    const char* const file = "cmake/ScfaAddressSanitizer.cmake";
    for (const auto& [from, to] : std::initializer_list<std::pair<const char*, const char*>>{
           {"IN ITEMS LINK_EXECUTABLE ", "IN ITEMS "},
           {"${_scfa_asan_thunk}\\\" <OBJECTS>", "${_scfa_asan_import}\\\" <OBJECTS>"},
           {"add_link_options(\"${_scfa_asan_import}\")", "link_libraries(\"${_scfa_asan_import}\")"},
         }) {
      ExpectFound(RuntimeInTheWrongPlace, Planted(texts, file, from, to), file, "no longer");
    }
  }

  TEST(
    OptimizeRules,
    TheMemoryTestsWatchTheEnginesBlocks
  )
  {
    const Texts texts = Checkout();
    const Breaches breaches = EngineBlocksNobodyWatches(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    const char* const rows = "cmake/settings/diagnose.cmake";
    const std::string on = std::string("WINDOWS ") + kEngineBlocks;
    ExpectFound(EngineBlocksNobodyWatches, Planted(texts, rows, on, "WINDOWS \"-- not now\""), rows, "not one row");
    ExpectFound(
      EngineBlocksNobodyWatches,
      Planted(texts, rows, "", "\nscfa_setting(x compile \"x\" FOR engine WHEN OPTIMIZED " + on + ")\n"),
      rows,
      "not one row"
    );
    ExpectFound(
      EngineBlocksNobodyWatches,
      Planted(texts, "src/CMakeLists.txt", "", "\nadd_compile_definitions(SCFA_BLOCKS_FROM_MALLOC)\n"),
      rows,
      "not one row"
    );
  }

  TEST(
    OptimizeRules,
    TheMemoryTestsLeaveExceptionsWhole
  )
  {
    const Texts texts = Checkout();
    const Breaches breaches = ReturnedLocalsMisjudged(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    const char* const rows = "cmake/settings/diagnose.cmake";
    const std::string on = std::string("WINDOWS ") + kReturnedOff;
    ExpectFound(ReturnedLocalsMisjudged, Planted(texts, rows, on, "WINDOWS \"-- not now\""), rows, "not one row");
    ExpectFound(
      ReturnedLocalsMisjudged,
      Planted(texts, rows, "LINUX \"-- exceptions work", std::string("LINUX ") + kReturnedOff + " # \""),
      rows,
      "not one row"
    );
    for (const std::string name : {"windows-x64-memory", "macos-arm64-memory", "linux-x64-memory", "linux-arm64-memory"}) {
      Texts turned = texts;
      std::string& presets = turned[kPresets];
      const std::size_t preset = presets.rfind("\"configurePreset\": \"" + name + "\"");
      const std::string strict = "strict_string_checks=1";
      const std::size_t said = presets.find(kReturnedOn, preset);
      if (name.starts_with("windows")) {
        presets.insert(presets.find(strict, preset) + strict.size(), std::string(":") + kReturnedOn);
      } else {
        presets.replace(said, std::string(kReturnedOn).size(), "detect_stack_use_after_return=0");
      }
      ExpectFound(ReturnedLocalsMisjudged, turned, kPresets, name.c_str());
    }
  }

  TEST(
    OptimizeRules,
    TheCallOfOthersStaysValid
  )
  {
    Texts texts = Checkout();
    const Breaches breaches = CallsOfOthersThatFail(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    ExpectFound(
      CallsOfOthersThatFail,
      Planted(texts, kPresets, "{ \"name\": \"clang-x64-release\",", "{ \"name\": \"windows-release\","),
      kPresets,
      "no preset clang-x64-release"
    );
    ExpectFound(
      CallsOfOthersThatFail,
      Planted(texts, "src/CMakeLists.txt", "add_executable(scfa_main ", "add_executable(game "),
      "src/CMakeLists.txt",
      "scfa_main"
    );
  }

  TEST(
    OptimizeRules,
    NoSourceChangesHowNumbersAreRounded
  )
  {
    Texts texts;
    for (const char* const part : {"src", "tools", "tests"}) {
      Read(texts, part, std::regex(R"(.*\.(h|hpp|hxx|inl|c|cc|cpp|cxx|m|mm))"));
    }
    std::erase_if(texts, [](const auto& each) {
      return each.first == "tests/launch/OptimizeRules.cpp"; // the plants below
    });
    EXPECT_TRUE(texts.contains("src/legacy/math/Libm.cpp"));
    const Breaches breaches = PragmasThatChangeNumbers(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    for (const std::string line :
         {"#pragma STDC FP_CONTRACT ON",
          "  #  pragma clang fp contract(fast)",
          "#pragma clang fp contract(off) reassociate(on)",
          "#pragma fp_contract (on)",
          "#pragma float_control(precise, off)",
          "#pragma STDC FENV_ACCESS ON",
          "_Pragma(\"STDC FP_CONTRACT ON\") float f();",
          "__pragma(fenv_access(on))"}) {
      ExpectFound(PragmasThatChangeNumbers, {{"src/Planted.cpp", "int a;\n" + line + "\n"}}, "src/Planted.cpp", line);
    }
    for (const std::string line :
         {"#pragma clang fp contract(off)", "#pragma fp_contract(off)", "#pragma STDC FP_CONTRACT OFF // everywhere"}) {
      EXPECT_TRUE(PragmasThatChangeNumbers({{"src/Planted.cpp", line + "\n"}}).empty()) << line;
    }
  }

  TEST(
    OptimizeRules,
    EachX87BlockNamesTheRegisters
  )
  {
    const Texts texts = EngineSources();
    EXPECT_TRUE(texts.contains("src/legacy/math/X87Math.cpp"));
    const Breaches breaches = X87PastTheMacro(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    for (const std::string block :
         {"__asm {\n  fld x\n  fsqrt\n  fstp x\n}",
          "__asm fsqrt\n",
          "_asm { fdiv y }",
          "__asm__ __volatile__(\"flds %0\\n\" \"fpatan\\n\" : \"=m\"(r));",
          "asm volatile(\"fldl2e\");",
          "__asm\n{\n  fidiv n\n}"}) {
      ExpectFound(X87PastTheMacro, {{"src/Planted.cpp", "void f()\n{\n" + block + "\n}\n"}}, "src/Planted.cpp", "");
    }
    for (const std::string block :
         {"__asm { fldcw word }",
          "__asm__ volatile(\"fnstcw %0\" : \"=m\"(x87));",
          "__asm\n{\n  mov eax, [esp+8]\n  call lua_call\n}",
          "SCFA_X87(\"fsqrt\\n\", ());",
          "// asm of the original: fsqrt\n"}) {
      EXPECT_TRUE(X87PastTheMacro({{"src/Planted.cpp", block}}).empty()) << block;
    }
    for (const std::string name : {"\"xmm0\"", "\"xmm5\"", "\"xmm7\"", "\"memory\""}) {
      ExpectFound(
        X87PastTheMacro, Planted(texts, "src/legacy/math/X87Block.h", name, "\"cc\""), "src/legacy/math/X87Block.h", ""
      );
    }
  }

  TEST(
    OptimizeRules,
    NoDirectCallReachesTheWrongClass
  )
  {
    Texts texts = EngineSources();
    const Breaches breaches = SharedInterfaces(texts);
    EXPECT_TRUE(breaches.empty()) << Tell(breaches);
    for (const std::string head :
         {"class Include final : public ID3DXInclude\n",
          "struct Include : ID3DXInclude ",
          "class Include: public ::ID3DXInclude\n",
          "class Include\n  : public moho::Other,\n    private virtual ID3DXInclude\n",
          "class Device::Include : public ID3DXInclude\n",
          "class [[maybe_unused]] Include : public ID3DXInclude\n",
          "class [[deprecated(\"a: b\")]] Include : public Of<int, char>, public ID3DXInclude\n"}) {
      texts["src/Planted.cpp"] = head + "{};\n";
      ExpectFound(SharedInterfaces, texts, "src/Planted.cpp", "ID3DXInclude");
    }
    const Breaches unmarked = LibrariesInterfacesNotMarked(texts);
    EXPECT_TRUE(unmarked.empty()) << Tell(unmarked);
    // The sound cue of the engine wraps the one of XACT, both behind this interface.
    const char* const sound = "src/moho/audio/AudioEngine.h";
    ExpectFound(
      LibrariesInterfacesNotMarked,
      Planted(texts, sound, "class [[clang::lto_visibility_public]] IXACTCue", "class IXACTCue"),
      sound,
      "IXACTCue"
    );
    const Breaches outside = OutsideInterfacesNotMarked(texts);
    EXPECT_TRUE(outside.empty()) << Tell(outside);
    const char* const steam = "src/online/SteamInterfaces.h";
    ExpectFound(
      OutsideInterfacesNotMarked,
      Planted(texts, steam, "class [[clang::lto_visibility_public]] ISteamApps", "class ISteamApps"),
      steam,
      "ISteamApps"
    );
    for (const std::string head : {"class IDriver\n", "struct IDriver ", "class IDriver final\n"}) {
      Texts planted = texts;
      planted["src/Planted.cpp"] = head + "{\npublic:\n  virtual int Version() = 0;\n};\n";
      ExpectFound(OutsideInterfacesNotMarked, planted, "src/Planted.cpp", "IDriver");
      planted["src/Own.cpp"] = "class Driver final : public scfa::IDriver\n{\n  int Version() override;\n};\n";
      EXPECT_TRUE(OutsideInterfacesNotMarked(planted).empty()) << head;
    }
    const Breaches taken = TexturesTakenForAnotherClass(texts);
    EXPECT_TRUE(taken.empty()) << Tell(taken);
    for (const std::string cast :
         {"static_cast<CD3DDynamicTextureSheet*>(mask.get())",
          "reinterpret_cast<const moho::CD3DDynamicTextureSheet*>(mask)",
          "static_pointer_cast<moho::RD3DTextureResource>(mask)"}) {
      texts["src/Planted.cpp"] = "auto sheet = " + cast + ";\n";
      ExpectFound(TexturesTakenForAnotherClass, texts, "src/Planted.cpp", cast.substr(0, cast.find('(')));
    }
    const char* const terrain = "src/moho/terrain/CWldTerrainRes.cpp";
    ExpectFound(
      TexturesTakenForAnotherClass,
      Planted(texts, terrain, "    mask = sheet;", "    mask = std::static_pointer_cast<RD3DTextureResource>(sheet);"),
      terrain,
      "RD3DTextureResource"
    );
  }

  /** The sources of these tests and the list of those that also run in a build that looks for wrong memory. */
  const Texts& LaunchTests()
  {
    static const Texts texts = [] {
      Texts all;
      Read(all, "tests/launch", std::regex(R"(.*(\.cpp|CMakeLists\.txt))"));
      return all;
    }();
    return texts;
  }

  /** ctest counts the program as one test, so a case that lost its name there would be missed by nobody. */
  Breaches NativeCasesWithoutTheirNames(
    const Texts& tests
  )
  {
    constexpr const char* kList = "tests/launch/CMakeLists.txt";
    constexpr const char* kUnseen = "the memory job no longer runs it, and stays green";
    static const std::regex native(
      R"(/(CompileProgramTests|GateTests|ReleaseCheckTests|ReleaseNotesTests|SourceGateTests|X87RegistersTests)\.cpp$)"
    );
    static const std::regex test(R"(\bTEST(?:_F)?\(\s*(\w+),\s*(\w+)\s*\))");
    static const std::regex name(R"(\n  (\w+\.\w+)(?=\n))");
    Breaches breaches;
    std::set<std::string> wanted{"OptimizeRules.EachPresetStopsAtAWarningOfCMake"}; // it reads CMakePresets.json
    std::set<std::string> all;
    std::set<std::string> listed;
    for (const auto& [file, text] : tests) {
      for (std::sregex_iterator it(text.begin(), text.end(), test), end; it != end; ++it) {
        const std::string one = (*it)[1].str() + "." + (*it)[2].str();
        all.insert(one);
        if (std::regex_search(file, native)) {
          wanted.insert(one);
        }
      }
    }
    if (const auto list = tests.find(kList); list != tests.end()) {
      const std::size_t from = list->second.find("set(_scfa_native\n");
      const std::string names =
        from == std::string::npos ? "" : list->second.substr(from, list->second.find(")", from) - from);
      for (std::sregex_iterator it(names.begin(), names.end(), name), end; it != end; ++it) {
        listed.insert((*it)[1]);
      }
    }
    for (const std::string& one : wanted) {
      if (!listed.contains(one)) {
        breaches.push_back({kList, 0, "_scfa_native leaves out " + one, kUnseen, "Add it there."});
      }
    }
    for (const std::string& one : listed) {
      if (!all.contains(one)) {
        breaches.push_back(
          {kList, 0, "_scfa_native names " + one + ", which is no test", kUnseen, "Write its new name."}
        );
      }
    }
    if (wanted.size() < 10) {
      breaches.push_back({kList, 0, "this rule no longer sees the native cases", kUnseen, "Mend this rule."});
    }
    return breaches;
  }

  TEST(
    OptimizeRules,
    TheNativeCasesHaveTheirNames
  )
  {
    const Breaches now = NativeCasesWithoutTheirNames(LaunchTests());
    EXPECT_TRUE(now.empty()) << Tell(now);
    constexpr const char* kList = "tests/launch/CMakeLists.txt";
    const auto expect = [&](const char* file, const std::string& from, const std::string& to, const std::string& part) {
      ExpectFound(NativeCasesWithoutTheirNames, Planted(LaunchTests(), file, from, to), kList, part);
    };
    expect(kList, "  X87Registers.AreRightOnceWritten\n", "", "leaves out X87Registers.AreRightOnceWritten");
    expect(
      "tests/launch/CompileProgramTests.cpp",
      "AnotherCheckoutFindsTheObject",
      "AnotherOne",
      "leaves out CompileProgram.An"
    );
    expect(kList, "  OptimizeRules.EachPresetStopsAtAWarningOfCMake\n", "", "leaves out OptimizeRules.EachPreset");
  }
} // namespace
