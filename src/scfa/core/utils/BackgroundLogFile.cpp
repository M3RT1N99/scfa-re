// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "scfa/core/utils/BackgroundLogFile.h"

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <streambuf>
#include <string>
#include <thread>

namespace scfa
{
  bool log_Background = true;

  namespace
  {
    // Past this much text waiting, the logging thread writes it itself (the writer thread fell behind).
    constexpr std::size_t kMaxPendingBytes = 16U << 20U;

    /** A stream buffer over a C file whose text the writer thread writes. */
    class BackgroundFileBuf final : public std::streambuf
    {
    public:
      explicit BackgroundFileBuf(
        std::FILE* const file
      )
        : mFile(file)
      {
        mWriter = std::thread([this] {
          WriterLoop();
        });
      }

      ~BackgroundFileBuf() override
      {
        {
          const std::lock_guard<std::mutex> guard(mTextLock);
          mStop = true;
        }
        mWake.notify_all();
        if (mWriter.joinable()) {
          mWriter.join();
        }
        WritePendingNow();
        std::fclose(mFile);
      }

      BackgroundFileBuf(const BackgroundFileBuf&) = delete;
      BackgroundFileBuf& operator=(const BackgroundFileBuf&) = delete;

      /** The crash path's write: skipped when the text or the file is held elsewhere. Neither takes nor frees memory.
       */
      void TryWritePendingNow() noexcept
      {
        const std::unique_lock<std::mutex> text(mTextLock, std::try_to_lock);
        const std::unique_lock<std::mutex> file(mFileLock, std::try_to_lock);
        if (text.owns_lock() && file.owns_lock()) {
          WriteText(mPending);
          mPending.clear();
        }
      }

    protected:
      int_type overflow(
        const int_type ch
      ) override
      {
        if (traits_type::eq_int_type(ch, traits_type::eof())) {
          return traits_type::not_eof(ch);
        }
        const char c = traits_type::to_char_type(ch);
        Append(&c, 1);
        return ch;
      }

      std::streamsize xsputn(
        const char* const text,
        const std::streamsize count
      ) override
      {
        if (count > 0) {
          Append(text, static_cast<std::size_t>(count));
        }
        return count;
      }

      int sync() override
      {
        if (!log_Background) {
          WritePendingNow();
          return 0;
        }
        {
          const std::lock_guard<std::mutex> guard(mTextLock);
          mFlushWanted = true;
        }
        mWake.notify_one();
        return 0;
      }

    private:
      void Append(
        const char* const text,
        const std::size_t count
      )
      {
        bool tooMuch = false;
        {
          const std::lock_guard<std::mutex> guard(mTextLock);
          mPending.append(text, count);
          tooMuch = mPending.size() > kMaxPendingBytes;
        }
        if (tooMuch) {
          WritePendingNow();
        }
      }

      void WritePendingNow()
      {
        std::string writing;
        {
          const std::lock_guard<std::mutex> guard(mTextLock);
          writing.swap(mPending);
        }
        const std::lock_guard<std::mutex> file(mFileLock);
        WriteText(writing);
      }

      // Under mFileLock.
      void WriteText(
        const std::string& text
      ) noexcept
      {
        if (!text.empty()) {
          (void)std::fwrite(text.data(), 1U, text.size(), mFile);
          (void)std::fflush(mFile);
        }
      }

      void WriterLoop()
      {
        std::string writing;
        std::unique_lock<std::mutex> text(mTextLock);
        while (!mStop) {
          mWake.wait_for(text, std::chrono::milliseconds(100), [this] {
            return mStop || mFlushWanted;
          });
          mFlushWanted = false;
          if (mPending.empty()) {
            continue;
          }
          writing.clear();
          writing.swap(mPending);
          text.unlock();
          {
            const std::lock_guard<std::mutex> file(mFileLock);
            WriteText(writing);
          }
          text.lock();
        }
      }

      std::FILE* mFile = nullptr;
      std::mutex mTextLock; // mPending, mFlushWanted, mStop
      std::mutex mFileLock; // the writes to mFile, so they keep their order
      std::condition_variable mWake;
      std::string mPending;
      bool mFlushWanted = false;
      bool mStop = false;
      std::thread mWriter;
    };

    /** The one `/log` file's stream; never freed before the end of the process. */
    class BackgroundLogStream final : public std::ostream
    {
    public:
      explicit BackgroundLogStream(
        std::FILE* const file
      )
        : std::ostream(nullptr)
        , mBuffer(file)
      {
        rdbuf(&mBuffer);
      }

      ~BackgroundLogStream() override;

      BackgroundFileBuf mBuffer;
    };

    BackgroundLogStream* sStream = nullptr;

    BackgroundLogStream::~BackgroundLogStream()
    {
      if (sStream == this) {
        sStream = nullptr;
      }
    }
  } // namespace

  std::ostream* OpenBackgroundLogFile(
    const char* const path
  )
  {
    std::FILE* const file = std::fopen(path, "w"); // text mode, as std::ofstream(path, out | trunc)
    if (file == nullptr) {
      return nullptr;
    }
    auto* const stream = new BackgroundLogStream(file);
    sStream = stream;
    return stream;
  }

  void FlushBackgroundLog() noexcept
  {
    if (sStream != nullptr) {
      sStream->mBuffer.TryWritePendingNow();
    }
  }
} // namespace scfa
