// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Stream.h"
#include "legacy/thread/Condition.h"
#include "scfa/core/containers/DList.h"

namespace scfa
{
  /**
   * Fixed-size 4KB chunk, chained via intrusive DList.
   */
  struct PipeStreamBuffer : DListItem<PipeStreamBuffer>
  {
    static constexpr size_t kSize = 4096;
    char mData[kSize];

    char* begin() noexcept
    {
      return mData;
    }
    char* end() noexcept
    {
      return mData + kSize;
    }

    [[nodiscard]] const char* begin() const noexcept
    {
      return mData;
    }
    [[nodiscard]] const char* end() const noexcept
    {
      return mData + kSize;
    }
  };

  /**
   * Pipe-like in-memory stream with blocking and non-blocking reads.
   * Layout and behavior follow the original Moho engine, with RAII and small safety fixes.
   */
  class PipeStream : public Stream
  {
  public:
    /**
     * Performs non-deleting teardown of pipe buffers/synchronization before Stream base teardown.
     */
    ~PipeStream() override;

    /**
     * Blocking read wrapper that dispatches to `DoRead(..., true)`.
     */
    size_t VirtRead(char* dst, size_t len) override;

    /**
     * Non-blocking read wrapper that dispatches to `DoRead(..., false)`.
     */
    size_t VirtReadNonBlocking(char* dst, size_t len) override;

    /**
     * Returns true when output is closed and no committed unread bytes remain.
     */
    bool VirtAtEnd() override;

    /**
     * Appends bytes into 4KB chunk buffers and publishes written range to readers.
     */
    void VirtWrite(const char* data, size_t size) override;

    /**
     * Publishes pending write head to read boundary or throws when closed.
     */
    void VirtFlush() override;

    /**
     * Closes the send lane when requested by mode and wakes waiting readers.
     */
    void VirtClose(Mode mode) override;

    /**
     * Returns true only when local read window is exhausted and `VirtAtEnd()` is true.
     */
    bool Empty();

    /**
     * Computes committed readable byte count across head/middle/tail chunk ranges.
     */
    size_t GetLength();

    /**
     * Added in our engine implementation: the published bytes the chunks hold, counting what was read of the first one
     * (at most 4 KiB too many); any thread may ask, as it leaves the read cursor alone.
     */
    size_t GetHeldLength();

    /**
     * Internal read loop that drains current buffers and optionally waits for new committed bytes.
     */
    size_t DoRead(char* dst, size_t len, bool doWait);

    /**
     * Initializes lock/condition/list state and allocates the first 4KB stream buffer.
     */
    PipeStream();

  protected:
    fa::mutex mLock{};
    BOOL mClosed{false};
    fa::condition mCond{};
    DList<PipeStreamBuffer, void> mBuff;

  private:
    PipeStreamBuffer* headNode() noexcept
    {
      return mBuff.front();
    }

    PipeStreamBuffer* tailNode() noexcept
    {
      return mBuff.back();
    }
  };

  // In a packed class glibc's condition lies between two 8-byte steps, and on ARM64 a wait on it ends with SIGBUS.
  static_assert(alignof(PipeStream) >= alignof(fa::condition));
} // namespace scfa
