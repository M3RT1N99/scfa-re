// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later

// What the commands make of the answers of the programs that they start, also when one does not start or fails. The
// programs are made up (programs.cmake), so nothing here writes a file.

// Engine addition: https://github.com/Draiget/scfa-re/issues/610
#include "Rules.h"

#include "moho/sim/SimChecksumMessage.h"

#include <array>
#include <string_view>

#if SCFA_PLATFORM_WINDOWS
#include <winsock2.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace
{
  // The commands that the tests start fetch no tools (cmake/launch/fetch.cmake).
  const bool kToolsAreGiven = [] {
#if SCFA_PLATFORM_WINDOWS
    return _putenv_s("SCFA_TOOLS_READY", "given") == 0;
#else
    return setenv("SCFA_TOOLS_READY", "given", 1) == 0;
#endif
  }();

  std::string Case(
    const std::string& name
  )
  {
    return rules::Prints(
      "-DCASE=" + name + " -P \"" + (rules::kSource / "tests/launch/programs.cmake").generic_string() + "\""
    );
  }

  /** What the Python program tests/launch/<file> prints. */
  std::string PythonSays(
    const std::string& file,
    const std::string& arguments = ""
  )
  {
#if SCFA_PLATFORM_WINDOWS
    const std::string python = "python";
#else
    const std::string python = "python3";
#endif
    return rules::Prints(
      "-E env " + python + " -B \"" + (rules::kSource / "tests/launch" / file).generic_string() + "\" " + arguments
    );
  }

  /** A server on this computer: the system accepts for it, and nobody ever answers. */
  class SilentServer
  {
  public:
    SilentServer()
    {
#if SCFA_PLATFORM_WINDOWS
      WSADATA data;
      WSAStartup(MAKEWORD(2, 2), &data);
#endif
      mSocket = socket(AF_INET, SOCK_STREAM, 0);
      sockaddr_in address{};
      address.sin_family = AF_INET;
      address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      auto* const any = reinterpret_cast<sockaddr*>(&address);
      bind(mSocket, any, sizeof address);
      listen(mSocket, 8);
#if SCFA_PLATFORM_WINDOWS
      int size = sizeof address;
#else
      socklen_t size = sizeof address;
#endif
      getsockname(mSocket, any, &size);
      port = ntohs(address.sin_port);
    }
    ~SilentServer()
    {
#if SCFA_PLATFORM_WINDOWS
      closesocket(mSocket);
      WSACleanup();
#else
      close(mSocket);
#endif
    }
    SilentServer(const SilentServer&) = delete;
    SilentServer& operator=(const SilentServer&) = delete;

    int port = 0;

  private:
#if SCFA_PLATFORM_WINDOWS
    SOCKET mSocket;
#else
    int mSocket;
#endif
  };
} // namespace

// A configure fetches everything at once, and each process marks the folder of the downloads. On Windows one that read
// the mark while another one replaced it was refused and ended: "Permission denied".
TEST(
  Programs,
  AMarkThatIsBeingReplacedEndsNobody
)
{
  EXPECT_EQ(Case("marked"), "here after 1\nhere after 3\nelsewhere after 21\n");
}

TEST(
  Programs,
  GetALongListInPartsThatStart
)
{
  EXPECT_EQ(Case("parts"), "all names\none of 40000 characters, then \"\"\n");
}

// Else `clean unused` deletes what a checkout on a disk that is not connected still needs.
TEST(
  Programs,
  ACheckoutOnADiskThatIsNotConnectedIsNotGone
)
{
  EXPECT_EQ(
    Case("places"),
    "/Volumes/on/repo: TRUE\n/Volumes/off/repo: FALSE\n/media/off/repo: FALSE\n/run/media/me/off/repo: FALSE\n"
    "/mnt/on/repo: TRUE\n/mnt/off/a/repo: FALSE\n//server/off/repo: FALSE\n/gone/repo: TRUE\n"
    "Windows, Y:/gone/repo: TRUE\nWindows, y:/repo: TRUE\nWindows, Z:/gone/repo: FALSE\n"
    "Windows, //server/on/repo: TRUE\nWindows, //server/off/repo: FALSE\n"
  );
}

// The build runs what is in the cache. And after a power failure the mark can be missing.
TEST(
  Programs,
  ACacheIsOurFolderAndNobodyElseWritesToIt
)
{
  EXPECT_EQ(
    Case("folders"),
    "with the mark: cache\n"
    "of another user: taken\n  it belongs to another user, or every user can write to it\n"
    "of a program that names us: taken\n  it has other files in it\n"
    "without the mark: free\n"
    "with a picture: taken\n  it has other files in it\n"
    "of something else: taken\n  it has other files in it\n"
  );
}

#if !SCFA_PLATFORM_WINDOWS
// On macOS the usual group of every account is the same one. Who may write into the cache or above it changes what this
// user builds (https://github.com/Draiget/scfa-re/issues/1032).
TEST(
  Programs,
  ACacheThatAnotherAccountCanChangeIsNotUsed
)
{
  const std::string work = rules::WorkFolder("cache-rights").generic_string();
  const std::string group =
    "  it can be written by each user of its group, which `chmod -R go-w <work>/above/cache` ends\n";
  const std::string above =
    "  it is in <work>/above, which belongs to another user or is open to others (`chmod go-w` ends that)\n";
  EXPECT_EQ(
    rules::Output(
      "umask 002; \"" SCFA_TEST_CMAKE "\" \"-DWORK=" + work + "\" -P \"" +
      (rules::kSource / "tests/launch/cache-rights.cmake").generic_string() + "\""
    ),
    "closed: free\nopen to staff: taken\n" + group + "built/ open to staff: taken\n" + group +
      "in a folder that is open to staff: taken\n" + above +
      "not there yet, in a folder that is open to staff: taken\n" + above +
      "open to all: taken\n  it belongs to another user, or every user can write to it\n" +
      "open to the user's own group: free\nin a folder that is open to all: taken\n" + above +
      "<work>/cache/built/one-1/files/inner/one\nopen: \n"
  );
}
#endif

TEST(
  Programs,
  ARecipeGetsItsWordsAsTheyAreWritten
)
{
  EXPECT_EQ(
    rules::Prints(
      "-DRUN=ASK -DJOBS=7 \"-DRECIPE=" + (rules::kSource / "tests/launch/recipe.cmake").generic_string() + "\" -P \"" +
      (rules::kSource / "cmake/ScfaBuildOnceRun.cmake").generic_string() + "\""
    ),
    "a;b  x]======]y $q \"w\" \\z 7\n"
  );
}

TEST(
  Programs,
  ReadTheNotesOfManyCheckouts
)
{
  EXPECT_EQ(Case("notes"), "1380 notes of checkouts that are gone, needed: \"\", not read: \"\"\n");
}

TEST(
  Programs,
  PrintALongList
)
{
  EXPECT_EQ(Case("print"), "all lines\n");
}

// A file with two names, one in the first part and one in the last, counts once. When nothing can be measured, the
// command says so once.
TEST(
  Programs,
  MeasureManyFilesOfTheCache
)
{
  EXPECT_EQ(
    Case("sizes"),
    "399 KiB\n"
    "Some sizes here are too small, as they could not be measured (du: no such file or directory).\n"
  );
}

TEST(
  Programs,
  EndACallToASilentServer
)
{
  const SilentServer server;
  EXPECT_EQ(
    Case("silence -DPORT=" + std::to_string(server.port)),
    "the server sent nothing for 1 seconds\ngit: Operation too slow\n"
  );
}

TEST(
  Programs,
  ThatDoNotTellWhetherTheClientRunsStopAnUpdate
)
{
  EXPECT_EQ(Case("client"), "lines-of-programs does not tell which programs run\n");
}

// While `clean unused` deletes, it has one lock at a time: macOS lets a program have 256 files open. And it looks
// again.
TEST(
  Programs,
  AreAskedAgainBeforeAnEntryGoes
)
{
  EXPECT_EQ(
    Case("entries"),
    "built/locked stays: in use by another build\n"
    "built/noted stays: in use by a checkout that began to need it\n"
    "deletes built/open with 1 lock\n"
    "built/open stays: it could not be deleted. Another program may have it open: C:/open\n"
    "deletes built/free with 1 lock\n"
  );
}

// Also behind a link, which says nothing here when it is right, and beside the mods. What they made goes.
TEST(
  Programs,
  DeleteAndReplaceOnlyWhatTheseCommandsMade
)
{
  const std::string logs = "tests/launch/logs";
  const std::string unknown = " stays: nothing in it says that `scfa` made it\n";
  EXPECT_EQ(
    Case("deletes"),
    logs + unknown + "README.md" + unknown + logs + " stays: it is not in cmake\n" + "README.md" + unknown +
      "README.md stays: somebody changed it meanwhile\n" + logs + unknown + "REMOVE_RECURSE " + logs +
      "/build.txt\nREMOVE_RECURSE " + logs + "/endings.txt\nREMOVE_RECURSE " + logs + "/not-run.txt\nREMOVE_RECURSE " +
      logs + "/tests.txt\nREMOVE_RECURSE " + logs + "\n"
  );
}

TEST(
  Programs,
  AnUpdateThatIsEndedAnywhereLeavesOneWholeMod
)
{
  std::string expected;
  for (const char* const folder : {"Ranges", "ranges", "Ranges-11"}) {
    for (const char* const settings : {"ON", "OFF"}) {
      expected += std::string("Ranges to ") + folder + ", settings " + settings + ": old;new\n";
    }
  }
  for (const char* const step : {"1", "2", "3", "4"}) {
    expected += std::string("refused ") + step + ": old: Access is denied. The old one stays\n";
  }
  expected += "a game at look 1: old: a game runs. The old one stays\n"
              "a game at look 2: old: a game runs. The old one stays\n"
              "other settings: old: /settings/Game.prefs stays: somebody changed it meanwhile. The old one stays\n";
  EXPECT_EQ(Case("swap"), expected);
}

// The new version comes only where each file is as FAF published it, or as the list says that the last update left
// there.
TEST(
  Programs,
  AnUpdateLeavesAModThatSomebodyEdited
)
{
  const std::string updated = ": .scfa-re-files=name = 'Ranges' x.lua=a2: \n";
  const std::string stays =
    ", so the mod stays. For the new version move /vault/mods/Ranges out of mods and get the mod "
    "in FAF's client\n";
  const std::string edited = " is not as FAF published it" + stays;
  const std::string unknown = " is a link, or a name with ; or [ in it keeps the files from being compared" + stays;
  EXPECT_EQ(
    Case("edited"),
    "untouched" + updated + "a file edited: x.lua=b1: x.lua" + edited +
      "a file added: hook/y.lua=b2 x.lua=a1: hook/y.lua" + edited + "a file deleted:: x.lua" + edited +
      "a link: x.lua=a link: x.lua" + unknown + "looked at" + updated +
      "not published any more: x.lua=a1: nothing shows whether you changed it, as FAF's version 10 could not be had "
      "(HTTP response code said error)" +
      stays + "listed" + updated + "listed and edited: .scfa-re-files=a0 mod_info.lua x.lua=b1: x.lua" + edited +
      "changed meanwhile: x.lua=b1: somebody changed it meanwhile\n"
      "changed at the move: x.lua=b1: somebody changed it meanwhile. The old one stays\n"
      "edited, a;b.lua: x.lua=b1: a" +
      unknown + "edited, y.lua;mod_info.lua: x.lua=b1 y.lua=b2: mod_info.lua" + unknown +
      "edited, [.lua: x.lua=b1: [.lua" + unknown
  );
}

TEST(
  Programs,
  TakeNoPageForAVersionOfAMod
)
{
  EXPECT_EQ(Case("answers"), "0: found\n0: \n22: none\n28: \n1.5\n");
}

namespace
{
  /** A file of not-clean.txt, of which only the lines `changed` are formatted, and what has to come out. */
  struct Part
  {
    const char* name;
    const char* mode;    // of tests/launch/formatter.cmake; with a path the formatter opens the file itself
    const char* changed; // "<first> <last>;..."
    std::string before;
    std::string after;              // the same as before: it stays as it is
    const char* says = "formatted"; // else why it stays
    std::string text = {};          // what a faulty part would make of it; empty: the part that `scfa format` finds
  };

  constexpr const char* kMore = "a part of it alone would change more than the layout";
  constexpr const char* kPath = "layout -DOPENS=ON";

  const std::string kTwo =
    "f {\n  if a {\n    g 'a,  b'; # c\n  }\n\n  if b {\n    h '\"' '['\n  }\n}\n\nk {\n  one\n}\n";
  const std::string kTwoOpen = kTwo.substr(0, kTwo.size() - 1); // its last line does not end

  /** `text` as a file of Windows. */
  std::string Crlf(
    const std::string& text
  )
  {
    return std::regex_replace(text, std::regex("\n"), "\r\n");
  }

  /** `text` with `now` in the place of `was`. */
  std::string With(
    std::string text,
    const std::string& was,
    const std::string& now
  )
  {
    return text.replace(text.find(was), was.size(), now);
  }

  const std::string kFirst = "f {\n  if a {\n    g 'a,  b'; # c\n  }\n";
  const std::string kFirstNow = "f {\n    if a {\n        g 'a,  b'; # c\n    }\n";
  const std::string kSecond = "  if b {\n    h '\"' '['\n  }\n}\n";
  const std::string kSecondNow = "    if b {\n        h '\"' '['\n    }\n}\n";
  const std::string kSorted = "#include b\n#include c\n#include d\n#include a\n";
  const std::string kAlike = "m {\n  \"x\"\n  p \"ab\"\n  f(ab)\n  h {\n\n    p \"ab\"\n\n\n    \"x\"\n}\n}\n";

  const std::vector<Part> kParts{
    // git takes the inner x for the outer one of the new text. The first piece alone, all that was changed, deletes two
    // lines.
    {"two spaces to four",
     "layout",
     "2 2",
     "if a {\n  x\n  if b {\n    x\n  }\n}\n\nc {\n  y\n}\n",
     "if a {\n    x\n    if b {\n        x\n    }\n}\n\nc {\n  y\n}\n"},
    {"lines that look alike",
     kPath,
     "4 4",
     kAlike,
     "m {\n    \"x\"\n    p \"ab\"\n    f(ab)\n    h {\n\n        p \"ab\"\n\n\n        \"x\"\n    }\n}\n"},
    {"one of two places", kPath, "7 7", kTwo, With(kTwo, kSecond, kSecondNow)},
    {"two changes close together", "layout", "3 3;7 7", kTwo, With(With(kTwo, kFirst, kFirstNow), kSecond, kSecondNow)},
    {"a brace moved", "braces", "2 2", "a\n{\n  x\n}\n\nb\n{\n}\n", "a {\n    x\n}\n\nb\n{\n}\n"},
    {"the last line", "layout", "12 13", kTwo, With(kTwo, "  one\n", "    one\n")},
    {"a deletion at the end of the file", "layout", "3 5", "  a\n\nb\n\n\n", "  a\n\nb\n"},
    {"carriage returns", kPath, "3 3", Crlf(kTwo), Crlf(With(kTwo, kFirst, kFirstNow))},
    {"carriage returns, the last line", "layout", "12 13", Crlf(kTwo), Crlf(With(kTwo, "  one\n", "    one\n"))},
    {"only its line ends are other ones", // so the two texts are the same: no line changes, not even line 0
     "layout",
     "0 0",
     Crlf("a {\n    b\n}\n"),
     Crlf("a {\n    b\n}\n"),
     "nothing to do"},
    {"some carriage returns",
     "layout",
     "1 1",
     "  a\r\n\n  b\n",
     "  a\r\n\n  b\n",
     "some of its lines end with a carriage return and some do not"},
    {"no last line end, elsewhere", "layout", "3 3", kTwoOpen, With(kTwoOpen, kFirst, kFirstNow)},
    {"no last line end, in the part", "layout", "12 13", kTwoOpen, With(kTwo, "  one\n", "    one\n")},
    {"nothing to do", "layout", "3 3", "k {\n  one\n}\n", "k {\n  one\n}\n", "nothing to do"},
    {"what CMake reads as its own",
     "layout",
     "1 1",
     "  a@at@;[1 ${x} \\\n\n  #cmakedefine y\n",
     "a@at@;[1 ${x} \\\n\n  #cmakedefine y\n"},
    // A sorted line is deleted in one place and written in another.
    {"sorted", "sorted", "4 4", kSorted + "\n  x\n", "#include a\n#include b\n#include c\n#include d\n\n  x\n"},
    // A formatter may change a string. A part of its change does so only in the lines that were changed.
    {"the inside of a string", "strings", "3 3", "'1  2'\n\n'3  4'\n\n'5  6'\n", "'1  2'\n\n'3 4'\n\n'5  6'\n"},
    {"a part that changes a string", "layout", "1 1", "  '1  2'\n", "  '1  2'\n", kMore, "'1 2'\n"},
    {"a part that loses a line", "layout", "1 1", "  a\nb\n", "  a\nb\n", kMore, "a\n"},
    {"a part that loses a line, opened by its path", kPath, "1 1", "  a\nb\n", "  a\nb\n", kMore, "a\n"},
    {"a part that writes a line twice", "layout", "1 1", "  a\nb\n", "  a\nb\n", kMore, "a\nb\nb\n"},
  };
} // namespace

// `scfa format` once deleted lines: a part of a formatter's change is not always a change that can stand alone.
TEST(
  Programs,
  FormattingAPartKeepsTheRest
)
{
  const std::filesystem::path work = rules::WorkFolder("format");
  std::filesystem::create_directories(work);
  const auto write = [&](const char* name, const std::string& text) {
    std::ofstream(work / name, std::ios::binary) << text;
  };
  for (const Part& part : kParts) {
    write("x.txt", part.before);
    std::string script =
      std::format("\"-DWORK={}\" \"-DCHANGED={}\" -DMODE={}", work.generic_string(), part.changed, part.mode);
    if (!part.text.empty()) {
      write("text", part.text);
      script += std::format(" \"-DTEXT={}\"", (work / "text").generic_string());
    }
    const std::string said =
      rules::Prints(script + " -P \"" + (rules::kSource / "tests/launch/format.cmake").generic_string() + "\"");
    std::ifstream file(work / "x.txt", std::ios::binary);
    const std::string after{std::istreambuf_iterator<char>(file), {}};
    EXPECT_EQ(after, part.after) << part.name;
    EXPECT_EQ(said, std::string(part.says) + "\n") << part.name;
  }
}

TEST(
  Programs,
  OfWindowsNameAFileAsGitDoes
)
{
  EXPECT_EQ(Case("finding"), "<a b/c/x.py> 12 S310 [*] a \\ b; c\n<a/x.py> 7 E501 long\n<>  \n");
}

TEST(
  Programs,
  PathKnowsTheFilesOfTheShellAndWhoseCheckoutItRuns
)
{
  const std::string said = Case("path");
  EXPECT_TRUE(said.starts_with(
    "in \"/no/home\": \n"
    "in \"\": HOME does not name your home folder, so nothing can be put there.\n"
    "zsh: /no/home/.zshenv\n"
    "zsh: /no/zsh/.zshenv\n"
    "fish: /no/home/.config/fish/config.fish\n"
  )) << said;
  // The script of `path`: whose the checkout around the current folder is comes before its program starts.
  const std::size_t owner = said.find("[ ! -O \"$each\" ]");
  const std::size_t stops = said.find("exit 1", owner);
  EXPECT_NE(owner, std::string::npos);
  EXPECT_LT(stops, said.find("exec \"$folder/scfa\"")) << said;
}

// Runs the commands as Linux has them, with no program to be found. A command reads its words before it asks one, so
// the answer to a wrong word is the same without Git, in a container whose Git refuses the folder, and outside a
// checkout. Windows, where CMake itself needs the path, reads the words with the same code.
#if SCFA_PLATFORM_WINDOWS
constexpr const char* kNoPrograms = "-DSCFA_HOST=linux-x64 ";
#else
constexpr const char* kNoPrograms = "-E env PATH=/nowhere \"" SCFA_TEST_CMAKE "\" -DSCFA_HOST=linux-x64 ";
#endif

// Each command, found by its file, refuses a word that it does not know before it starts anything. Those whose first
// line says "options]" hand the word on to the game or to ctest. With --dry-run a command that takes the word changes
// nothing.
TEST(
  Programs,
  StopAtAWordThatTheyDoNotKnow
)
{
  const std::filesystem::path commands = rules::kSource / "cmake/launch/commands";
  const std::string script = "-P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- ";
  std::vector<std::string> cases{
    "build --dry-run release -DNO_VALUE",
    "build --dry-run release -DSCFA_*=ON",
    "build --dry-run dev -DSCFA_MODE=PLAIN",
    "build --dry-run dev -DSCFA_MODE:INTERNAL=PLAIN",
    "build --dry-run dev server moon",
    "build --dry-run dev launcher",
    "build --dry-run server dev",
    "package --dry-run -DSCFA_COMPILER_CACHE=ON"
  };
  for (const auto& entry : std::filesystem::recursive_directory_iterator(commands)) {
    if (entry.path().extension() != ".cmake") {
      continue;
    }
    std::string first;
    std::ifstream file(entry.path());
    std::getline(file, first);
    if (!first.contains("options]")) {
      std::string words = entry.path().lexically_relative(commands).replace_extension().generic_string();
      std::ranges::replace(words, '/', ' ');
      cases.push_back(words + " --dry-run --no-such-option");
    }
  }
  EXPECT_GT(cases.size(), 1U);
  for (const std::string& words : cases) {
    const std::string said = rules::Prints(script + words);
    EXPECT_TRUE((said.contains("Its arguments: ") || said.contains("Write: ")) && !said.contains("CMake Error"))
      << words << ": " << said;
#if !SCFA_PLATFORM_WINDOWS
    const std::string alone = rules::Prints(kNoPrograms + script + words);
    EXPECT_TRUE(alone.contains("Its arguments: ") || alone.contains("Write: "))
      << words << " asks a program before it reads its words: " << alone;
#endif
  }
}

TEST(
  Programs,
  ADryRunMayStandBehindTheKindOfBuild
)
{
  // Shown as another computer, on which no command runs anything: also without the rule this test starts no build.
  const std::string script =
    "-DSCFA_HOST=linux-x64 -P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- ";
  for (const std::string command : {"build", "play", "test"}) {
    for (const std::string kind : {"dev", "release", "debug", "release game"}) {
      const std::string words = command + " " + kind + " --dry-run";
      const std::string said = rules::Prints(script + words);
      EXPECT_TRUE(said.contains("cmake --build")) << words << ": " << said;
      EXPECT_FALSE(said.contains("--dry-run")) << words << " hands the word on, and would start the command: " << said;
    }
  }
  // Behind an option of the game it is still ours, and the game gets what stands behind a lone --.
  EXPECT_FALSE(rules::Prints(script + "play debug /windowed --dry-run").contains("--dry-run"));
  EXPECT_TRUE(rules::Prints(script + "play debug /windowed -- --dry-run").contains("/windowed --dry-run"));
  // As this computer, whose `test release` runs this test: ctest works in the folder at that moment. That stops a
  // build, and no dry run. With -R nothing asks Git for the change.
  const std::string own = rules::Prints(
    "-P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- --dry-run test release -R launch"
  );
  EXPECT_TRUE(own.contains("cmake --build")) << own;
}

// ctest reads its options after the build, which takes minutes. So the commands that hand options on ask it before.
TEST(
  Programs,
  AnOptionThatCtestDoesNotTakeStopsBeforeTheBuild
)
{
  // The build only prints a word there: without the rule, none starts either.
  const std::string script = "-P \"" + (rules::kSource / "tests/launch/asked.cmake").generic_string() + "\" -- ";
  for (const std::string wrong : {"--processor x86-sse2", "-R launch --no-such-option", "--repeat nonsense"}) {
    const std::string said = rules::Prints(script + wrong);
    EXPECT_TRUE(said.contains("nothing was built") && said.contains("Its arguments: ")) << wrong << ": " << said;
    EXPECT_FALSE(said.contains("builds\n")) << wrong << ": " << said;
  }
  for (const std::string right :
       {"-R launch", "-R \"a;b[c]d|e\" -E f", "--output-on-failure", "--repeat until-fail:3"}) {
    EXPECT_EQ(rules::Prints(script + right), "builds\n") << right;
  }
  // Each way of `test` looks at them in the same place.
  const std::string dry =
    "-DSCFA_HOST=linux-x64 -P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- --dry-run ";
  for (const std::string command : {"test dev", "test release", "test races", "test memory", "test coverage"}) {
    EXPECT_TRUE(rules::Prints(dry + command + " -R").contains("-R needs <regex> behind it.")) << command;
    for (const std::string right : {"-R launch", "--rerun-failed", "-R \"a;b[c]d|e\" -E f"}) {
      const std::string said = rules::Prints(dry + command + " " + right);
      EXPECT_TRUE(said.contains("cmake --build")) << command << " " << right << ": " << said;
    }
  }
}

// Each system builds each of its programs alone, says where it is, and hands -D on to configure. Only Windows has the
// map editor.
TEST(
  Programs,
  BuildTakesOneProgram
)
{
  const std::string script = " -P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- ";
  constexpr std::array<std::array<const char*, 4>, 10> kCases{{
    {"windows-x64", "game", "scfa_main", "src/main_x64.exe"},
    {"windows-x64", "server", "server", "src/server_x64.exe"},
    {"windows-x64", "headless", "headless", "src/headless_x64.exe"},
    {"windows-x64", "editor", "scfa_editor", "src/editor/ScfaEditor_x64.exe"},
    {"linux-x64", "game", "scfa_client", "scfa_client"},
    {"linux-x64", "server", "server", "server"},
    {"linux-x64", "headless", "headless", "headless"},
    {"macos-arm64", "game", "scfa_client", "scfa_client"},
    {"macos-arm64", "server", "server", "server"},
    {"macos-arm64", "headless", "headless", "headless"},
  }};
  for (const auto& [host, program, target, file] : kCases) {
#if !SCFA_PLATFORM_MACOS // xcode-select, which names Xcode's tools
    if (std::string(host) == "macos-arm64") {
      continue; // its file asks for Xcode's tools first
    }
#endif
    const std::string words = std::string("build dev ") + program + " -DSCFA_UI_TEXTURES=OFF";
    const std::string said = rules::Prints("-DSCFA_HOST=" + std::string(host) + script + "--dry-run " + words);
    const std::string preset = std::string(host) + "-dev";
    EXPECT_TRUE(said.contains(" --target " + std::string(target) + "\n")) << host << " " << words << ": " << said;
    EXPECT_TRUE(said.contains("-DSCFA_UI_TEXTURES=OFF")) << host << " " << words << ": " << said;
    EXPECT_TRUE(said.contains("build/" + preset + "/" + file + "\n")) << host << " " << words << ": " << said;
  }
  const std::string editor = rules::Prints("-DSCFA_HOST=linux-x64" + script + "--dry-run build dev editor");
  EXPECT_TRUE(editor.contains("the map editor is a program for Windows") && !editor.contains("cmake --build"))
    << editor;
}

// Each was taken without a word: the game got the first two and ignored them, and the last ones built every package and
// played every recorded game.
TEST(
  Programs,
  AWordInTheWrongPlaceIsRefused
)
{
  const std::string script =
    std::string(kNoPrograms) + "-P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() + "\" -- ";
  constexpr std::array<std::array<const char*, 2>, 5> kCases{{
    {"--dry-run perf release", "Write: "},
    {"--dry-run build dev OFF", "OFF"},
    {"--dry-run play debug /windowed 1920 1080 --processor any", "--processor"},
    {"--dry-run package OFF", "OFF"},
    {"--dry-run package game --target linux-x64 --processor OFF", "OFF"},
  }};
  for (const auto& [words, answer] : kCases) {
    const std::string said = rules::Prints(script + words);
    EXPECT_TRUE(said.contains(answer) && !said.contains("cmake --build")) << words << ": " << said;
  }
  const std::string zero = rules::Prints(script + "--dry-run test release replays 0");
  EXPECT_TRUE(zero.contains("--replays-of")) << "The game 0 was taken for none, so for all: " << zero;
}

// The sim writes the line in its own words, and the tools find it by theirs. When only one of the two changed, each
// game that differed from its recording passed (https://github.com/Draiget/scfa-re/pull/864).
TEST(
  Programs,
  AGameThatDiffersFailsTestReplays
)
{
  const auto judge = [](const std::string& arguments) {
    return PythonSays("replay_verdict.py", arguments);
  };
  EXPECT_EQ(judge("\"\""), "pass None\n");
  const std::string own(32, 'a');
  const std::string recorded(32, 'b');
  char line[256];
  std::snprintf(line, sizeof line, moho::kChecksumMismatchFormat, 500, own.c_str(), recorded.c_str(), "Somebody");
  const std::string differs = '"' + std::string(line) + '"';
  EXPECT_EQ(judge(differs), "desync 500\n") << line;

  // Of a stretch: what matches is no pass, and only a checksum that both sides have counts. The engine drops one that
  // came too late, and says nothing that these tools read.
  EXPECT_EQ(judge("\"\" 505 500:b"), "stretch None\n");
  EXPECT_EQ(judge("\"\" 505 500:a"), "desync 500\n");
  EXPECT_EQ(judge("\"\" 505 450:z"), "incomplete None\n");
  EXPECT_EQ(judge("\"\" 499 500:b"), "incomplete None\n");
  EXPECT_EQ(judge(differs + " 505 500:b"), "desync 500\n") << line;
  EXPECT_EQ(judge("\"\" 1000 450:z end"), "incomplete None\n");
  EXPECT_EQ(judge("\"\" 1000 450:z,500:b end"), "incomplete None\n") << "one that matches hides none that is missing";
  EXPECT_EQ(judge("\"\" 1000 500:b,550:d end"), "stretch None\n") << "Other left at beat 500";
}

// With a type CMake does not see that a declared option was read, and the build would refuse it.
TEST(
  Programs,
  AnOptionReachesConfigureWithoutItsType
)
{
  const std::string said = rules::Prints(
    "-P \"" + (rules::kSource / "cmake/launch/scfa.cmake").generic_string() +
    "\" -- build --dry-run debug -DONE:BOOL=ON -DTWO:string=a:STRING=b -DTHREE:PATH=c"
  );
  EXPECT_TRUE(said.contains(" -DONE=ON -DTWO=a:STRING=b -DTHREE:PATH=c")) << said;
}

TEST(
  Programs,
  ReadTheNameOfEachChangedFile
)
{
  EXPECT_EQ(
    Case("names"), "<src/a[1;.cpp>\n<src/a \"b\".cpp>\n<src/line\nend.cpp>\n<src/back\\new.cpp>\n<src/x.cpp>\n"
  );
}

TEST(
  Programs,
  AScriptStartsOnlyWithAPythonThatIsNewEnough
)
{
  const std::string install = ". To install it:\n  get python\n";
  const auto runs = [](const std::string& part) {
    return "  runs ;;python3;a.py\n  runs check--" + part + ";;python3;b.py\n";
  };
  EXPECT_EQ(
    Case("old-python"),
    "[5.1.9]\nThis needs Python 5.2 or newer, and this one is 5.1.9" + install +
      "  status 1\n  did not run, as it needs Python 5.2 or newer, and this one is 5.1.9" + install + "[5.2.0]\n" +
      runs("1") + "[6.0]\n" + runs("2") + "[]\nThis needs Python 5.2 or newer, and none is here" + install +
      "  status 1\n  did not run, as it needs Python 5.2 or newer, and none is here" + install
  );
}

// All games of a run copy their points from the cache before the first one starts.
TEST(
  Programs,
  ARunCopiesNoMorePointsThanItMay
)
{
  EXPECT_EQ(
    Case("copies"),
    "  copies built/replay-point-aa-300\n"
    "  Game 2 plays from its start: with its point the run would write more for points than 10% of the free disk "
    "(SCFA_POINTS_SHARE)\n"
    "  copies built/replay-point-cc-100\n"
    "  deletes tmp/3\n"
    "40000 bytes, the largest 30000\n"
  );
}

// Points would take any space on the drive, or a game that starts from one would lose it.
TEST(
  Programs,
  TheOldestPointGoesAndNoneInUse
)
{
  EXPECT_EQ(
    Case("points"),
    "one too many\n  deletes built/replay-point-abc-2\n"
    "the oldest is in use\n  deletes built/replay-point-abc-3\n"
    "all are in use\n"
    "too large together\n  deletes built/replay-point-abc-2\n"
    "as large as they may be\n"
    "on a disk that is nearly full\n  deletes built/replay-point-abc-2\n  deletes built/replay-point-abc-1\n"
    "there, with another share\n"
    "another number\n"
    "one was never finished\n  deletes built/replay-point-abc-1\n"
  );
}

// What somebody sets counts, and a word that is no number of them starts no build.
TEST(
  Programs,
  ThePointsTakeWhatAPersonAllows
)
{
  EXPECT_EQ(Case("points-said"), "none new (game 1: [a]; 1 more); $5\n");
  EXPECT_EQ(Case("points-settings"), "7 points, 8%\n");
  EXPECT_EQ(Case("points-settings -DKEPT=3 -DSHARE=0"), "3 points, 0%\n");
  for (const std::string wrong : {"-DKEPT=007", "-DKEPT=many", "-DSHARE=101", "-DSHARE=1GB"}) {
    const std::string said = Case("points-settings " + wrong);
    EXPECT_TRUE(said.starts_with("The environment variable SCFA_POINTS_")) << wrong << ": " << said;
  }
}

// A run counts each copy of a point before it is written, and all of them take no more than their share of the free
// disk. On macOS and Linux the system also stops a file at half of what is free, so that a fault of headless cannot
// fill the disk. Windows has no such limit: there headless stops by itself, as on the others (KeyframeFileTests.cpp,
// NeverReachesTheDiskOverItsLimit).
TEST(
  Programs,
  ARunWritesNoMoreForItsPointsThanItMay
)
{
  const auto started =
    [](const std::string& name, [[maybe_unused]] const std::string& half, const std::string& limits) {
#if SCFA_PLATFORM_WINDOWS
    return name + ": no limit of the system " + limits + "\n";
#else
    return name + ": " + half + " SIG_IGN " + limits + "\n";
#endif
  };
  const std::string tooLittle =
    "it needs 20.0 MB, and of the 10.0 MB that a run may write for its points 10.0 MB are left";
  const std::string leftForSecond =
    "it needs 20.0 MB, and of the 25.0 MB that a run may write for its points 5.0 MB are left";
  const std::string nothingLeft = "nothing is left of the 0.0 MB that a run may write for its points";
  const std::string enough = started("enough", "5000000000", "1000000000:250000000");
  const std::string copied = started("much was copied", "5000000000", "1097000000:31750000");
  const std::string little = started("too little", "50000000", "saves none no point was saved: " + tooLittle);
  const std::string share = started("another share", "50000000", "50000000:12500000");
  const std::string noShare = started("no share", "5000000000", "saves none no point was saved: " + nothingLeft);
  EXPECT_EQ(
    PythonSays("replay_point.py"),
    enough + enough + copied + copied + started("enough for one", "125000000", "25000000:10000000") +
      started("enough for one", "125000000", "saves none no point was saved: " + leftForSecond) +
      "Saved points: none new (game 1: " + leftForSecond +
      "); this run wrote 20.0 MB for points, and may write 25.0 MB, 10% of the free disk\n" + little + little +
      "Saved points: none new (game 0: " + tooLittle +
      "; 1 more); this run wrote 0.0 MB for points, and may write 10.0 MB, 10% of the free disk\n" + share + share +
      noShare + noShare + "Saved points: none new (game 0: " + nothingLeft +
      "; 1 more); this run wrote 0.0 MB for points, and may write 0.0 MB, 0% of the free disk\n" +
      started("others write too", "5000000000", "1000000000:499999950") +
      started("a system without a limit", "5000000000", "1000000000:500000000")
  );
}

// headless packs a point while it saves it and stops at its limit by itself, so each system saves them. The tools keep
// one only when headless called it whole, and start from none that is damaged.
TEST(
  Programs,
  OnlyAWholePointIsKeptAndUsed
)
{
  const std::string damaged =
    " 0 False [] the saved point 990-4.point.zst is damaged, so the game is played from its start\n";
  EXPECT_EQ(
    PythonSays("replay_keep.py"),
    "asked: --keyframe-limits 100000000:50000000\n"
    "whole: 990-5000.point.zst 8\n"
    "  Saved points: 1 new; this run wrote 0.0 MB for points, and may write 100.0 MB, 10% of the free disk\n"
    "not named by headless: 4 no point was saved: headless ended without a word about it\n"
    "not finished: 4 no point was saved: headless has not finished it\n"
    "another size than headless said: 3 no point was saved: it has 3 bytes and not the 4 that headless said\n"
    "another file beside it: 5 no point was saved: in its folder is not one file but a.bin.header a.bin.zst\n"
    "saved in the stretch: 4 no point was saved: it was saved at beat 1000, not before the stretch\n"
    "no word of headless: 0 no point was saved: headless ended without a word about it\n"
    "over the limit: 50000000 no point was saved: packed it is larger than 50000000 bytes\n"
    "  Saved points: none new (game 1: packed it is larger than 50000000 bytes); this run wrote 50.0 MB for points, "
    "and may write 100.0 MB, 10% of the free disk\n"
    "the game differed before it: 4 no point was saved: the game differs from its recording before beat 991\n"
    "a good point: 990 True ['from.point']\n"
    "a damaged point:" +
      damaged + "a cut point:" + damaged + "a point that is too long:" + damaged +
      "a full disk: 0 False [] No space left on device, so the game is played from its start\n"
      "as the player who stayed: None\n"
      "as the player who had left: 1050\n"
  );
}

// A stretch that the player did not mean would be searched for nothing, so each form gives the beats it says, and what
// is no form, no beat or no stretch is refused before anything is built. `;` parts the words, as CMake does.
TEST(
  Programs,
  AStretchIsReadInEachFormAndRefusedInAnyOther
)
{
  const auto read = [](const std::string_view words) {
    return Case("stretch \"-DWORDS=" + std::string(words) + "\"");
  };
  constexpr std::array<std::array<std::string_view, 2>, 23> kForms{{
    {"--from;2:12.50", "1325 to end, and <>\n"},
    {"--from;132.500s", "1325 to end, and <>\n"},
    {"--from;2:12.00", "1320 to end, and <>\n"},
    {"28013263;--from;1325;--to;1345", "1325 to 1345, and <28013263>\n"},
    {"--from;1325;--for;20", "1325 to 1345, and <>\n"},
    {"--to;1345;--for;20", "1325 to 1345, and <>\n"},
    {"--for;20;28013263;--from;1325", "1325 to 1345, and <28013263>\n"},
    {"--from;1325", "1325 to end, and <>\n"},
    {"--to;1345", "0 to 1345, and <>\n"},
    {"--to;20;--for;20", "0 to 20, and <>\n"},
    {"--around;1325", "1225 to 1425, and <>\n"},
    {"--around;1325;--for;20", "1315 to 1335, and <>\n"},
    {"--from;2:12;--to;2:12.5", "1320 to 1325, and <>\n"},
    {"--from;132.5s;--for;2s", "1325 to 1345, and <>\n"},
    {"--from;2m12.5s;--for;1m", "1325 to 1925, and <>\n"},
    {"--from;1h2m3s;--for;2m", "37230 to 38430, and <>\n"},
    {"--from;1h", "36000 to end, and <>\n"},
    {"--from;1:02:12.5", "37325 to end, and <>\n"},
    {"--from;0:08.9;--for;0:01", "89 to 99, and <>\n"}, // no octal number
    {"--from;62:00", "37200 to end, and <>\n"},
    {"--from;0;--to;1:00:00", "0 to 36000, and <>\n"},
    {"--around;2:12.5;--for;0:02", "1315 to 1335, and <>\n"},
    {"--from;007;--to;010", "7 to 10, and <>\n"},
  }};
  for (const auto& [words, beats] : kForms) {
    EXPECT_EQ(read(words), beats) << words;
  }
  constexpr std::array<std::string_view, 33> kRefused{
    "--from;1336;--to;1336",
    "--from;1336;--to;2:13.6",
    "--to;0",
    // Mixes that say too little, too much or two things.
    "--for;20",
    "--from;1;--to;9;--for;8",
    "--around;50;--from;1",
    "--around;50;--to;90",
    "--from;1;--from;2",
    "--around;1325;--for;20;--for;30",
    // A word without its value.
    "--from",
    "--from;--to;9",
    "--from;1;--for",
    "--around",
    // No beats: before the start, behind the end, nothing between.
    "--from;9;--to;8",
    "--from;-1;--to;8",
    "--to;8;--for;9",
    "--from;8;--for;0",
    "--around;8;--for;0",
    // No time.
    "--from;1.5",
    "--from;2:12.55",
    "--from;1.25s",
    "--from;2:60",
    "--from;1h75m",
    "--from;2:5",
    "--from;1:60:00",
    "--from;1:2:03",
    "--from;1:02:03:04",
    "--from;2:",
    "--from;:12",
    "--from;12.s",
    "--from;s",
    "--from;+5",
    "--from;ten",
  };
  for (const std::string_view words : kRefused) {
    const std::string said = read(words);
    EXPECT_TRUE(said.contains("Its arguments: ") && !said.contains(", and <") && !said.contains("CMake Error"))
      << words << ": " << said;
  }
  // The words that work in its place, also where 100 beats before it there is no game.
  EXPECT_TRUE(read("--from;1336;--to;2:13.6").contains("at beat 1336. To look at one place: --around 1336"));
  EXPECT_TRUE(read("--from;5;--to;5").contains("at beat 5. To look at one place: --from 5 --for 200"));
}

namespace
{
  std::string OnWindows(
    const std::string& name
  )
  {
    return rules::Prints(
      "\"-DWINDOWS_CASE=" + name + "\" -P \"" + (rules::kSource / "tests/launch/windows.cmake").generic_string() + "\""
    );
  }
} // namespace

// Free, a program that works in it, and a PowerShell that cannot look: that is no program, and the reason is said.
TEST(
  Programs,
  TellOnWindowsWhetherAFolderIsInUse
)
{
  EXPECT_EQ(
    OnWindows("folder in use"),
    "\"\"\n\"a program that works in it\"\n\"nobody can tell which program: PowerShell fails (1). \"\n"
  );
}

TEST(
  Programs,
  ShowTheClientOnWindowsInAJavaOfItsOwn
)
{
  EXPECT_EQ(OnWindows("client"), "FAF's client runs\n");
}

TEST(
  Programs,
  OfGitTellOnWindowsWhetherAFolderCanBeWritten
)
{
  EXPECT_EQ(OnWindows("health"), "can write: ON\ncan write: OFF\ncan write: ON\n");
}

TEST(
  Programs,
  FindOnWindowsTheFoldersThatTheClientWrote
)
{
  EXPECT_EQ(OnWindows("paths of FAF"), "//server/share/FA\nC:/Users/O\"Brien/FA\n");
}

// A link with the cache that fails is made again without it, and only that one decides.
TEST(
  Programs,
  LinkAlsoWhenTheCacheIsDamaged
)
{
  const std::string plain = "/out:a b.exe;@game.rsp";
  const std::string cached =
    "lld-link " + plain + ";/lldltocache:/no/cache;/lldltocachepolicy:cache_size_bytes=4g:prune_after=720h\n";
  const std::string again = "again without the cache: " + plain + "\n";
  const std::string text = OnWindows("link");
  const std::string linux = "lld-link " + plain +
    ";-Xlinker;--thinlto-cache-dir=/no/cache;-Xlinker;--thinlto-cache-policy=cache_size_bytes=4g:prune_after=720h\n";
  const std::string macos = "lld-link " + plain +
    ";-Xlinker;-cache_path_lto;-Xlinker;/no/cache;-Xlinker;-prune_after_lto;-Xlinker;2592000"
    ";-Xlinker;-max_relative_cache_size_lto;-Xlinker;5\n";
  EXPECT_TRUE(text.starts_with(
    linux + "with the cache: 0\n" + macos + "with the cache: 0\n" + cached + "with the cache: 0\n" + cached + again +
    "Linked without /no/cache, which begins anew. With it the linker said:\nwith the cache: 1\n" + cached + again
  )) << text;
  EXPECT_NE(text.find("The link failed: 1"), std::string::npos) << text;
}

// A name that is not found costs no error: the function is compiled as if no game had been recorded.
// The best one that still fits the code: a profile of another program makes nothing faster.
TEST(
  Programs,
  TheGameTakesTheProfileThatFitsIt
)
{
  EXPECT_EQ(
    Case("profiles"),
    "-DSCFA_PGO_PROFILE=/own;-DSCFA_PROFILE=ON /own\n"
    "-DSCFA_PGO_PROFILE=/own;-DSCFA_PROFILE=ON /own\n"
    "  Not used, because it fits only 49 % of the functions by now: /own\n"
    "-DSCFA_PGO_PROFILE=;-DSCFA_PROFILE=ON /stored\n"
    "  Not used, because it fits only 49 % of the functions by now: /own\n"
    "  Not used, because it fits only 12 % of the functions by now: /stored\n"
    "-DSCFA_PGO_PROFILE=;-DSCFA_PROFILE=OFF \n"
    "-DSCFA_PGO_PROFILE=;-DSCFA_PROFILE=ON /stored\n"
    "-DSCFA_PGO_PROFILE=;-DSCFA_PROFILE=OFF \n"
    "/own: TRUE\n"
    "/own: FALSE\n"
    "/own: FALSE\n"
    ": TRUE\n"
    "  No profile is stored for this processor and appleclang-21: the release is built without one.\n"
    "Not released: beside /stored is no .matches, so nothing tells whether it still fits. "
    "scfa profile --store writes both.\n"
    "  ends with 1\n"
    "  50 % of the functions of /stored are found. At least 50 % are needed.\n"
    "  49 % of the functions of /stored are found. At least 50 % are needed.\n"
    "Not released: the profile has to be recorded again, with scfa profile and profile --store.\n"
    "  ends with 1\n"
  );
}

// CMake's cache does not name a compiler that a toolchain file sets, and `profile` then found no llvm-profdata.
TEST(
  Programs,
  TheCountsAreReadByTheToolBesideTheCompiler
)
{
  EXPECT_EQ(Case("recorder"), "<appleclang-21> </llvm/bin/clang++>\n<> <>\n/llvm/bin/llvm-profdata\n");
}

TEST(
  Programs,
  AProfileIsAskedWithTheCommandsOfTheBuild
)
{
  const std::string look = "|-w|-fprofile-use=/new|-mllvm|-print-after=pgo-instr-use|-c|-o|/dev/null|";
  const std::string names = "|-mllvm|-static-func-full-module-prefix=false";
  EXPECT_EQ(
    Case("share"),
    "100\n37\n0\n"
    "clang++|-DA=b c|-O2" +
      names + look + "/r/a.cpp\n" +                   //
      "clang++|-O2" + names + look + "a.cpp\n" +      //
      "clang++" + names + "|-O2" + look + "a.cpp\n" + //
      "clang-cl|/nologo|/O2" + names + look + "a.cpp\n"
  );
}

TEST(
  Programs,
  FitAProfileToEachCheckout
)
{
  EXPECT_EQ(
    Case("profile"),
    "<10AAC28>\n<DF47CACF>\n<4B2D122C>\n<22A83724>\n<9085EABD>\n<>\n"
    "[]\n"
    "[it names 1 source files by their folder, such as /home/eve/src/lua/A.cpp: no other checkout finds their "
    "functions]\n"
    "[it names 1 source files by their folder, such as F:\\eve\\A.cpp: no other checkout finds their functions]\n"
    "[1 of the 3 source files that it names are not in this checkout, such as src/moho/Gone.cpp. At least 80 % have to "
    "be]\n"
    "[it names no source file: this is no profile of the engine]\n"
  );
}

// The system's sin and cos are not the same everywhere: a game that calls them leaves the others' game.
TEST(
  Programs,
  OnlyABuildNobodyPlaysGoesWithoutTheMathCheck
)
{
  const std::string needed = "  headless;check\n  scfa_client;check\n";
  std::string all;
  for (const char* const type : {"Release", "RelWithDebInfo", "MinSizeRel"}) {
    all += "<" + std::string(type) + ">\n" + needed;
  }
  all += "<Debug>\n  says: Debug build: the simulation's math calls are not checked. Use it to find faults, not to "
         "play with "
         "others\n";
  for (const char* const type : {"<debug>", "<Debugged>", "<>", "<Other>", "none"}) {
    all += type + ("\n" + needed);
  }
  all += "counts, RECORD\n  says: A build that records a profile: the simulation's math calls are not checked. It is "
         "not for playing\n";
  for (const char* const mode : {"PLAY", "RELEASE", "TEST", ""}) {
    all += "counts, " + std::string(mode) + "\n" + needed;
  }
  EXPECT_EQ(Case("math"), all);
}

// Clang names the early section otherwise than GCC, and a look that knows one name only stops each right game.
TEST(
  Programs,
  TheOrderIsReadInTheMapOfEachLinker
)
{
  std::string expected;
  for (const std::string linker : {"lld", "lld-with-zeros", "lld-link"}) {
    const std::string wrong = "  FATAL_ERROR: headless: static initializers do not run in the order of the link: ";
    expected += "<" + linker +
      ">\n  STATUS: headless: the static initializers of 3 early and 3 ordinary files run in the order of the link\n" +
      wrong + "B.cpp before A.cpp\n" + wrong +
      "C.cpp before B.cpp\n  FATAL_ERROR: headless: cmake/ScfaStartOrder.cmake no longer sees the order of the early "
      "static initializers: it knows 0 of 0\n";
  }
  EXPECT_EQ(Case("starts"), expected);
}

// The oldest version counts and each newer one, a release candidate comes before its release, and a folder that is too
// old hides none that is new enough. `scfa health` hears of each tool that is another one than the released game's.
TEST(
  Programs,
  ABuildTakesTheFirstToolThatIsNewEnough
)
{
  EXPECT_EQ(
    Case("minimums"),
    "[5.1.9] a clang 5.2.0 or newer, and this one is 5.1.9. To install it:\n"
    "[5.2.0-rc1] a clang 5.2.0 or newer, and this one is 5.2.0-rc1. To install it:\n"
    "[5.2.0git] a clang 5.2.0 or newer, and this one is 5.2.0git. To install it:\n"
    "[5.2.0] \n"
    "[5.3.0-rc1] \n"
    "[6.0.0] \n"
    "[] a clang 5.2.0 or newer, and none is here. To install it:\n"
    "clang version 5.2.0 (https://github.com/llvm) is 5.2.0\n"
    "Ubuntu clang version 5.2.0 (++2026) is 5.2.0\n"
    "clang version 6.0.0git (abc) is 6.0.0git\n"
    "clang version 5.2.0-rc3 is 5.2.0-rc3\n"
    "of /a-5.1.0;/b-5.4.0;/c-6.0.0: /b-5.4.0\n"
    "of /a-5.2.0;/b-6.0.0: /a-5.2.0\n"
    "of /a-5.1.0;/b-5.0.0: /a-5.1.0\n"
    "of : \n"
    "differs: the LINUX one 6.0.0. The released game is built with 5.2.0, and both are right\n"
    "differs: the MACOS one 6.0.0. The released game is built with 5.2.0, and both are right\n"
    "FATAL_ERROR: A package with the version of a release is made with a clang 5.2.0, and this one is 6.0.0. To "
    "install it:\n  get it\n"
    "FATAL_ERROR: A package with the version of a release is made with a clang 5.2.0, and this one is 6.0.0. To "
    "install it:\n  get it\n"
  );
}

// A Mac can have several Xcodes, and the active one is seldom the one with the game's compiler
// (https://github.com/Draiget/scfa-re/issues/827).
TEST(
  Programs,
  ABuildFindsTheXcodeWithItsCompiler
)
{
  const std::string applications = "/Applications/Xcode_";
  const std::string inside = ".app/Contents/Developer";
  const std::string old = applications + "9" + inside;
  const std::string recent = applications + "10" + inside;
  const auto takes = [](const std::string& chosen) {
    return "  /llvm/bin/clang++, DEVELOPER_DIR=" + chosen + "\n";
  };
  const auto changes = [&](const std::string& folder) {
    return "  NOTICE: NOTE: This build uses " + folder +
      ": the active Xcode has the macOS SDK 1.0.0, and the build needs <pin>.\n" + takes(folder);
  };
  const std::string stops =
    "  FATAL_ERROR: The build needs a macOS SDK <pin> or newer, and this one is 1.0.0. To install it:\n"
    "  the newest Xcode, from the App Store or beside yours from https://xcodereleases.com\n";
  // The newest Xcode is what does not fit a release here.
  const std::string itsXcode =
    " To install it:\n"
    "  an Xcode with the macOS SDK <pin>, beside yours from https://xcodereleases.com, which names the SDK of each\n";
  const auto stopsRelease = [&](const std::string& has) {
    return "  FATAL_ERROR: A package with the version of a release is made with a macOS SDK <pin>, and this one is " +
      has + "." + itsXcode;
  };
  const std::string fetches =
    "  FATAL_ERROR: The build needs LLVM <llvm> or newer, and this one is 1.0.0. To install it:\n  scfa fetch\n";
  EXPECT_EQ(
    Case("xcodes"),
    "<the active one of two>\n" + takes("") + "<the other one of two>\n" + changes(old) +
      "<both but not the active tools>\n" + changes(recent) + "<none of two>\n" + stops + takes("") +
      "<a newer one is active>\n" + takes("") + "<a newer one beside one that is too old>\n" + changes(recent) +
      "<a release, and a newer one is active>\n  NOTICE: NOTE: This build uses " + old +
      ": the active Xcode has the macOS SDK 99.0.0, and the build needs <pin>.\n" + takes(old) +
      "<a release, and only a newer one>\n" + stopsRelease("99.0.0") + takes("") +
      "<a release, and only an older one>\n"
      "  FATAL_ERROR: The build needs a macOS SDK <pin> or newer, and this one is 1.0.0." +
      itsXcode + stopsRelease("1.0.0") + takes("") + "<one>\n" + takes("") + "<only Apple's tools>\n" + takes("") +
      "<only Apple's tools, another version>\n" + stops + takes("") + "<an LLVM that is too old>\n" + fetches +
      takes("")
  );
}

// CMake keeps the compiler of a build folder for good: https://github.com/Draiget/scfa-re/issues/1090
TEST(
  Programs,
  ABuildFolderKeepsOneCompiler
)
{
  EXPECT_EQ(
    Case("compilers"),
    "the same: \na raise: --fresh\nthe system's, and one was fetched: --fresh\nthe system's: \n"
    "an own LLVM, in one of Xcode: --fresh\nan own LLVM: \n"
  );
}

TEST(
  Programs,
  ABuildFolderGetsTheNewNinja
)
{
  EXPECT_EQ(
    Case("ninjas"),
    "/right/ninja, Ninja: \n/right/ninja, Visual Studio 17 2022: \n"
    "/old/ninja, Ninja: -DCMAKE_MAKE_PROGRAM=/right/ninja\n/old/ninja, Visual Studio 17 2022: \n"
    "/gone/ninja, Ninja: -DCMAKE_MAKE_PROGRAM=/right/ninja\n/gone/ninja, Visual Studio 17 2022: \n"
  );
}

// CMake names an option that nobody reads only once in a folder. The compiler keeps its place in the cache.
TEST(
  Programs,
  AMisspeltOptionIsRefusedEachTime
)
{
  EXPECT_EQ(
    Case("options"),
    "macos-arm64-play-configure: cmake;--preset;macos-arm64-play;-Werror=unused-cli;-USCFA_PROCESSOR;-USCFA_MISSPELT;"
    "-DSCFA_PROCESSOR=a;-DSCFA_MISSPELT=ON\n"
    "macos-arm64-test-configure: cmake;--preset;macos-arm64-test;-DOF_PLAY=mine;-Werror=unused-cli;-UOTHER;"
    "-DOTHER:BOOL=a=b;-DCMAKE_CXX_COMPILER=c\n"
    "release-linux-x64-configure: cmake;--fresh;--preset;release-linux-x64;-Werror=unused-cli;-DSCFA_MISSPELT=ON;"
    "-DSCFA_PROCESSOR=v3\nrelease-linux-x64-build: \n"
  );
}

// Only Ninja's files say in which order a program is linked, and without them nobody can compare.
TEST(
  Programs,
  NoReleaseGoesWithoutTheLookAtTheOrder
)
{
  const std::string only = "game: the order of its static initializers can be read only in a build with Ninja "
                           "(cmake -G Ninja), and this one is for ";
  EXPECT_EQ(
    Case("order"),
    "<Ninja RELEASE>\n  looks\n<Ninja PLAY>\n  looks\n<Ninja DEBUG>\n<Xcode RELEASE>\n  FATAL_ERROR: " + only +
      "Xcode. People would get this game unchecked.\n<Xcode PLAY>\n  NOTICE: NOTE: " + only +
      "Xcode.\n<Ninja Multi-Config PLAIN>\n  NOTICE: NOTE: " + only + "Ninja Multi-Config.\n<Xcode DEBUG>\n"
  );
}

TEST(
  BuildMode,
  EachConfigureOfAFolderHasTheConfigurationOfItsMode
)
{
  EXPECT_EQ(
    rules::Prints("-P \"" + (rules::kSource / "tests/launch/mode.cmake").generic_string() + "\""),
    "RELEASE Release\nRELEASE Release\nRELEASE Release\nDEBUG Debug\nDEBUG Debug\n" // one folder, then another mode
    "PLAIN Release\nPLAIN Release\n"                                                // nobody chose anything
    "DEBUG Debug\nDEBUG Debug\n"                                                    // a person chose Debug
    "RELEASE Release\nRELEASE Release\n"                                            // a folder that has CMake's Debug
    "RELEASE Release\nDEBUG Release\nDEBUG Release\n"                               // the type is given again
  ) << "a game would be built without optimization after the second configure on Windows";
}

// A clone in WSL, used from Windows by its \\wsl.localhost path: CMake asked for the lock without an end, and the
// command stood there for hours with a processor core at work.
TEST(
  Programs,
  ADiskWithoutLocksIsRefusedAndNotAskedForever
)
{
  const std::string said = Case("locks");
  EXPECT_TRUE(said.starts_with(
    "== ON\n  has the lock\n  \"\"\n== OFF\n  \"a disk without locks: Windows has none on that of <folder> (Incorrect "
    "function.)"
  )) << said;
  EXPECT_TRUE(said.contains("  ends: <folder>/build-x is locked by a disk without locks: ")) << said;
  EXPECT_TRUE(said.contains("== CLOSED\n  \"a folder where no lock can be made, <folder>: ")) << said;
  EXPECT_FALSE(said.contains("never come back")) << said;
}

// Windows has no ThreadSanitizer, so `test races` hands itself over to the Linux in WSL. Where that lacks something it
// starts nothing, says what to do and does not count as passed; a race found there fails it here.
TEST(
  Programs,
  WhatWindowsCannotDoRunsInWslOrSaysWhy
)
{
  const std::string said = Case("wsl") + "== ";
  const auto of = [&](const std::string& name) {
    const std::string head = "== " + name + "\n";
    const std::size_t at = said.find(head);
    if (at == std::string::npos) {
      return "no case " + name + " in " + said;
    }
    const std::size_t begin = at + head.size();
    return said.substr(begin, said.find("== ", begin) - begin);
  };
  const std::string ends = "  ends what has our mark\n";
  const std::string start = "  locks build/linux-x64-races.wsl\n" + ends;
  const auto run = [&](const std::string& root) {
    return "  starts --exec  env  GIT_CONFIG_COUNT=1  GIT_CONFIG_KEY_0=safe.directory  GIT_CONFIG_VALUE_0=" + root +
      "  SCFA_INSIDE=1  SCFA_OUTPUT=  SCFA_WSL_RUN=<mark>-<run>  sh  ./scfa  test  races  -R  a b|c\n" + ends;
  };
  const std::string windows = run("/mnt/c/a b");
  EXPECT_TRUE(of("ready").ends_with(start + windows)) << said;
  EXPECT_TRUE(of("in the disk of WSL").ends_with(start + run("/home/x/scfa"))) << said;
  EXPECT_FALSE(of("in the disk of WSL").contains("slow")) << said;
  EXPECT_TRUE(of("a race").contains("which is slow") && of("a race").ends_with(windows + "  ends with 8\n")) << said;
  constexpr std::array<std::array<const char*, 2>, 7> kLacks{{
    {"no WSL", "As administrator: wsl --install -d Ubuntu-22.04, then"},
    {"no Linux", "wsl --install -d Ubuntu-22.04"},
    {"WSL 1", "wsl --set-version"},
    {"no compiler",
     "  ERROR: no pkg-config\n      install it\n  ERROR: no clang\nIn this folder: wsl sudo bash tools/"},
    {"no CMake", "scfa needs CMake\nIn this folder: wsl sudo bash tools/linux/toolchain.sh --client\n"},
    {"another Linux", "is debian 13. `wsl --install -d Ubuntu-22.04` installs it beside yours"},
    {"a worktree", "fatal: not a git repository: C:/x/.git\nOne made by `git worktree add`"},
  }};
  for (const auto& [name, advice] : kLacks) {
    const std::string text = of(name);
    EXPECT_TRUE(text.contains(" did not run: ") && text.contains(advice)) << text;
    EXPECT_TRUE(!text.contains("starts ") && text.ends_with("  ends with 1\n")) << text;
  }

  // What a run left is ended and named, by the next one or by itself, and the result stays that of the run.
  const std::string left = "  Left over in WSL, and ended: 56 scfa_tests\n";
  EXPECT_TRUE(of("cut off before").ends_with(" that was cut off, and ended: 12 ninja, 34 ld.lld\n" + windows)) << said;
  EXPECT_TRUE(of("left something").ends_with(windows + left + "  ends with 1\n")) << said;
  EXPECT_TRUE(
    of("left what cannot be ended")
      .ends_with("  Left over in WSL, and ended: 56 scfa_tests!\n  Left over in WSL, and still there: 78 ninja\n")
  ) << said;
  const std::string stuck = of("cut off before, and cannot be ended");
  EXPECT_TRUE(stuck.contains(" and still there: 78 ninja\n") && !stuck.contains("starts ")) << stuck;
  EXPECT_TRUE(stuck.ends_with("  ends with 1\n")) << stuck;

  // `clean` asks before it deletes, starts no Linux only to ask, and keeps what nobody can tell about.
  const std::string asks = "  asks who works in build/x\n";
  EXPECT_EQ(of("nobody works"), asks + "  \"\"\n");
  EXPECT_EQ(of("somebody works"), asks + "  \"ninja (process 78) in WSL\"\n");
  EXPECT_EQ(of("nobody can tell"), asks + "  \"a program that WSL does not name\"\n");
  const std::string unknown = "  \"a program that nobody can name, as WSL does not answer\"\n";
  EXPECT_EQ(of("WSL does not answer"), unknown);
  EXPECT_EQ(of("nobody may ask for the service"), unknown);
  EXPECT_EQ(of("the service of WSL is stopped"), "  \"\"\n");
  EXPECT_EQ(of("WSL was removed"), "  \"\"\n");
  EXPECT_EQ(of("the last Linux was removed"), "  \"\"\n");
  EXPECT_EQ(of("no WSL is there"), "  \"\"\n");
  EXPECT_EQ(of("only another Linux runs"), "  \"\"\n");
  EXPECT_EQ(of("no Linux runs"), "  \"\"\n");
  EXPECT_EQ(
    of("the names of a folder"),
    "  c:/a b/build\n  d:\n  /mnt/wsl/x\n  /home/x\n  C:/x\n  /mnt/c/a b/build\n  /mnt/d\n  /mnt/wsl/x\n  /home/x\n  "
    "C:/x\n"
  );
  EXPECT_EQ(of("a run from Windows"), "  claims build/linux-x64-races.wsl.lock\n  \"process 9\"\n");
  EXPECT_EQ(of("the build of another command"), "  \"\"\n");
}

// It ended well without a word, as if it had looked at something. The list of files that are not clean is looked at in
// any case: it can name a script that this change deletes.
TEST(
  Programs,
  ScriptsSaysWhenNoneIsChanged
)
{
  EXPECT_EQ(
    Case("scripts"),
    "No changed script, workflow or Python file to look at. Every one: scfa test dev scripts --all\n"
    "looks at files:\nlooks at files:ALL\n"
  );
  EXPECT_EQ(Case("scripts -DKINDS=python"), "looks at files:\nlooks at files:ALL\n");
  EXPECT_EQ(
    Case("scripts -DKINDS=list"),
    "Only the list of files that are not clean yet is changed: that no file is new in it\nlooks at files:\n"
    "looks at files:ALL\n"
  );
}

// Nobody can read tmp/logs while a workflow runs: its own log says how far a step is, and what runs when nothing moves
// on.
TEST(
  Programs,
  AWorkflowTellsAStepThatStandsFromOneThatWorks
)
{
  const std::string work = rules::WorkFolder("progress").generic_string();
  const auto log = [&](const std::string& works) {
    return rules::Prints(
      "\"-DWORK=" + work + "\" -DWORKS=" + works + " -P \"" +
      (rules::kSource / "tests/launch/progress.cmake").generic_string() + "\""
    );
  };
  const std::string working = log("ON");
  const std::regex later("step: [2-5] of 9"); // a busy machine misses a second, and with it one of the steps
  EXPECT_TRUE(std::regex_search(working, later) && working.contains("status 1")) << working;
  EXPECT_FALSE(working.contains("a_test_that_waits")) << working;
  const std::string standing = log("OFF");
  EXPECT_TRUE(standing.contains("step: 1 of 9, the same for ")) << standing;
  EXPECT_TRUE(standing.contains("what runs: a_test_that_waits") && standing.contains("status 1")) << standing;
}

// GitHub answers 504 for a while now and then. What is not there, or is another file, is not there the next time
// either.
TEST(
  Programs,
  AskAServerAgainThatRefusesForTheMoment
)
{
  EXPECT_EQ(
    Case("refused"),
    " a 200, failure:\n"
    " a 504, 1 s, a 200, failure:\n"
    " a 504, b 404, 1 s, a broken, 2 s, a 200, failure:\n"
    " a 404, b 404, failure:  a: HTTP response code said error  b: HTTP response code said error\n"
    " a other, b 404, failure:  a: SHA256 other, expected 200  b: HTTP response code said error\n"
    " a 504, b 404, 1 s, a 504, 2 s, a 504, 4 s, a 504, 8 s, a 504, 16 s, a 504, failure:"
    "  b: HTTP response code said error  a: HTTP response code said error\n"
    " 503 without a reason: ON\n"
    " 404 with 503 in a header: OFF\n"
    " a proxy's 403, which curl calls a broken connection: OFF\n"
    " half a file: ON\n"
    " silence: ON\n"
    " no such server: OFF\n"
    " no connection: OFF\n"
    " git, error: 504: ON\n"
    " git, error: 404: OFF\n"
    " git, error: 5040: OFF\n"
    " git, RPC failed; HTTP 403 The requested URL returned error: 403: OFF\n"
    " git, RPC failed; curl 56 reset by peer: ON\n"
    " git, Could not connect to server: OFF\n"
    " git, repository 'x' not found: OFF\n"
  );
}
