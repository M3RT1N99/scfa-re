// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <chrono>
#include <string>

namespace moho
{
  /**
   * Added in our engine implementation: how a computer keeps up with a match, for its log. Called each frame on the
   * main thread with how long the last one took; once a minute it returns what the minute's frames, the beats the main
   * thread took over from the sim and the sim's ticks took. On Linux and Android also how long both threads ran and how
   * long they waited for a CPU, which tells a processor with too much to do from a slow one, and where the frames were
   * made. Empty in between, and outside a match.
   */
  [[nodiscard]] std::string PACE_Frame(bool inMatch, float seconds);

  /// Counts one beat's data as taken over on the main thread while it lives.
  class CPaceBeat
  {
  public:
    CPaceBeat() = default;
    CPaceBeat(const CPaceBeat&) = delete;
    CPaceBeat& operator=(const CPaceBeat&) = delete;
    ~CPaceBeat();

  private:
    std::chrono::steady_clock::time_point mStart = std::chrono::steady_clock::now();
  };

  /// Counts one tick of the sim, on its thread.
  void PACE_SimTick(float milliseconds);
} // namespace moho
