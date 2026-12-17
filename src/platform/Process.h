// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

/**
 * Added in our engine implementation (in-game launcher plan, WP2): running a helper program and reading what it
 * prints, one interface with one implementation per platform. The lobby client runs FAF's faf-uid with it.
 *
 * - Windows (src/platform/windows/ProcessWindows.cpp): CreateProcessW with no window, both outputs through pipes.
 * - POSIX (src/platform/posix/ProcessPosix.cpp): posix_spawn with both outputs through pipes.
 *
 * OpenInBrowser hands a web page to the system's browser: the FAF sign-in page. CurrentProgram, CurrentArgs and Start
 * let the game start itself again, on another featured mod's files.
 */

#include <chrono>
#include <expected>
#include <memory>
#include <string>
#include <vector>

#include "platform/PlatformDefines.h"

namespace platform::process
{
  struct Output
  {
    int exitCode = -1;
    std::string out;
    std::string err;
  };

  /**
   * Runs `program` with `args` (each one argument, quoted as needed), with no window, and waits for it to end. A
   * program still running after `timeout` is stopped, and that is an error, as is one that can't start.
   */
  [[nodiscard]] std::expected<Output, std::string>
  Run(const std::string& program, const std::vector<std::string>& args, std::chrono::milliseconds timeout);

  /**
   * Opens `url` (http or https only; anything else is refused) in the system's browser and returns once the system took
   * it or refused it.
   */
  [[nodiscard]] std::expected<void, std::string> OpenInBrowser(const std::string& url);

#if SCFA_PLATFORM_ANDROID // an app starts no programs
  /**
   * Android's opener for OpenInBrowser: the system opens pages for the window system (SDL, through the app's Java
   * side), which sets this when it starts (src/platform/posix/WindowSdlPosix.cpp). Any thread may call it.
   */
  extern bool (*gOpenInBrowserHook)(const char* utf8Url);

  /**
   * The game's logs for a bug report, where a computer opens their folder (moho/app/NetworkTray.h): the app gathers
   * them (this run's /log file, the run's before it, the crash report) and hands them to the system's share sheet.
   */
  [[nodiscard]] std::expected<void, std::string> ShareLogs();

  /** The app's side of ShareLogs, set by the window system as gOpenInBrowserHook is. */
  extern bool (*gShareLogsHook)();
#endif

  /** The running program's process id: the updater's setup waits for it to end before it swaps the files. */
  [[nodiscard]] unsigned long CurrentProcessId();

  /** The running program's own file, as a full path. */
  [[nodiscard]] std::expected<std::string, std::string> CurrentProgram();

  /**
   * The running program's arguments as it was started with them, without the program itself. Windows: the process's own
   * command line read as CommandLineToArgvW reads it (UTF-8 here); Linux: /proc/self/cmdline.
   */
  [[nodiscard]] std::vector<std::string> CurrentArgs();

  /** One program above the running one: the program that started it, or one further up. */
  struct Ancestor
  {
    std::string program; ///< its file, a full path where the system gives one, else its name
    std::string product; ///< Windows: the product name in its version resource; empty elsewhere or without one
  };

  /**
   * The programs above the running one, its parent first, at most `depth` of them. The list ends early at a program
   * that has ended or that the system doesn't let this one look at.
   */
  [[nodiscard]] std::vector<Ancestor> Ancestors(int depth);

  /**
   * Starts `program` with `args` (each one argument, quoted as needed) and doesn't wait for it: it runs on after this
   * program ends. Same working folder and environment; no handle or pipe is passed on.
   */
  [[nodiscard]] std::expected<void, std::string>
  Start(const std::string& program, const std::vector<std::string>& args);

  /**
   * Added in our engine implementation (docs/CLIENT_SERVER.md "The master server"): a program this one runs beside
   * itself and ends with itself: the server of a game the player hosts. Its output goes to `logFile`; it ends when
   * `Stop` is called or the `Child` goes, and when this program ends at all (Windows: a job object that closes with
   * the process; POSIX: the child asks the kernel for SIGTERM when its parent dies, Linux only, and `Stop` sends it).
   */
  class Child
  {
  public:
    /** Starts `program` with `args` in `workingFolder`, its output (both streams) to `logFile`. */
    [[nodiscard]] static std::expected<std::unique_ptr<Child>, std::string> Spawn(
      const std::string& program,
      const std::vector<std::string>& args,
      const std::string& workingFolder,
      const std::string& logFile
    );
    ~Child();
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;

    /** Still running; false once it ended (then `ExitCode` holds its code). */
    [[nodiscard]] bool Running();
    [[nodiscard]] int ExitCode() const noexcept
    {
      return mExitCode;
    }
    /** Asks it to end (Windows: ends it; POSIX: SIGTERM) and waits up to `wait` for it, then ends it outright. */
    void Stop(std::chrono::milliseconds wait);

  private:
    Child() = default;
    struct SNative;
    std::unique_ptr<SNative> mNative;
    int mExitCode = -1;
  };
} // namespace platform::process
