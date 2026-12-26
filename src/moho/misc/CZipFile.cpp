// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. SPDX-License-Identifier: AGPL-3.0-or-later
#include "moho/misc/CZipFile.h"

#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "scfa/core/containers/String.h"
#include "scfa/core/streams/BinaryReader.h"
#include "scfa/core/streams/FileStream.h"
#include "scfa/core/utils/Logging.h"
#include "moho/console/CConCommand.h"
#include "moho/misc/StartupHelpers.h"
#include "platform/NanSign.h"

namespace
{
  constexpr std::uint32_t kZipLocalFileHeaderMagic = 0x04034B50u;
  constexpr std::uint32_t kZipCentralDirectoryFileHeaderMagic = 0x02014B50u;
  constexpr std::uint32_t kZipEndOfCentralDirectoryMagic = 0x06054B50u;
  constexpr std::uint32_t kInvalidZipOffset = 0xFFFFFFFFu;
  constexpr std::size_t kZipDirectoryScanTailLimit = 0x10016u;

  constexpr std::uint16_t kZipCompressionStored = 0u;
  constexpr std::uint16_t kZipCompressionDeflated = 8u;
  constexpr std::uint16_t kZipDataDescriptorFlag = 0x0008u;

  [[nodiscard]] bool ReadWholeZipDirectory(
    scfa::Stream& stream,
    std::uint32_t directoryOffset,
    std::uint32_t directorySize,
    std::uint32_t entryCount,
    std::vector<char>& outBytes
  );

#pragma pack(push, 1)
  struct SZipCentralDirectoryFileHeader
  {
    std::uint32_t mSignature = 0;
    std::uint16_t mVersionMadeBy = 0;
    std::uint16_t mVersionNeeded = 0;
    std::uint16_t mGeneralPurposeFlags = 0;
    std::uint16_t mCompressionMethod = 0;
    std::uint16_t mDosTime = 0;
    std::uint16_t mDosDate = 0;
    std::uint32_t mCrc32 = 0;
    std::uint32_t mCompressedSize = 0;
    std::uint32_t mUncompressedSize = 0;
    std::uint16_t mFileNameLength = 0;
    std::uint16_t mExtraFieldLength = 0;
    std::uint16_t mFileCommentLength = 0;
    std::uint16_t mDiskNumberStart = 0;
    std::uint16_t mInternalFileAttributes = 0;
    std::uint32_t mExternalFileAttributes = 0;
    std::uint32_t mLocalHeaderOffset = 0;
  };

  struct SZipEndOfCentralDirectoryRecord
  {
    std::uint32_t mSignature = 0;
    std::uint16_t mDiskNumber = 0;
    std::uint16_t mDiskWithCentralDirectory = 0;
    std::uint16_t mEntriesOnThisDisk = 0;
    std::uint16_t mTotalEntries = 0;
    std::uint32_t mCentralDirectorySize = 0;
    std::uint32_t mCentralDirectoryOffset = 0;
    std::uint16_t mCommentLength = 0;
  };
#pragma pack(pop)

  /**
   * Added in our engine implementation: reads the whole central directory and checks that `entryCount` records fit it
   * exactly as the entry-by-entry parse would walk them. On false the stream is back at its start.
   */
  bool ReadWholeZipDirectory(
    scfa::Stream& stream,
    const std::uint32_t directoryOffset,
    const std::uint32_t directorySize,
    const std::uint32_t entryCount,
    std::vector<char>& outBytes
  )
  {
    static const bool disabled = moho::CFG_GetArgOption("/nozipbulk", 0u, nullptr);
    if (disabled || directorySize == 0U) {
      return false;
    }
    outBytes.resize(directorySize);
    bool walks = stream.Read(outBytes.data(), directorySize) == directorySize;
    std::size_t cursor = 0U;
    for (std::uint32_t index = 0U; walks && index < entryCount; ++index) {
      SZipCentralDirectoryFileHeader header{};
      if (cursor + sizeof(header) > outBytes.size()) {
        walks = false;
        break;
      }
      std::memcpy(&header, outBytes.data() + cursor, sizeof(header));
      cursor += sizeof(header) + header.mFileNameLength + header.mExtraFieldLength + header.mFileCommentLength;
      walks = header.mSignature == kZipCentralDirectoryFileHeaderMagic && cursor <= outBytes.size();
    }
    if (!walks) {
      outBytes.clear();
      (void)stream.VirtSeek(
        scfa::Stream::ModeReceive, scfa::Stream::OriginBegin, static_cast<std::int64_t>(directoryOffset)
      );
    }
    return walks;
  }

  static_assert(sizeof(SZipCentralDirectoryFileHeader) == 0x2E, "SZipCentralDirectoryFileHeader size must be 0x2E");
  static_assert(sizeof(SZipEndOfCentralDirectoryRecord) == 0x16, "SZipEndOfCentralDirectoryRecord size must be 0x16");

  struct ZipFileEntrySharedDeleter
  {
    static void operator()(
      moho::CZipFileEntry* const entry
    ) noexcept
    {
      if (entry != nullptr) {
        entry->mName.tidy(true, 0U);
        delete entry;
      }
    }
  };

  [[nodiscard]] [[nodiscard]] [[nodiscard]] [[nodiscard]] [[nodiscard]]
  /**
   * Finds one canonical zip-entry name in the name-index map and returns the
   * map head sentinel when no exact match exists.
   */
  [[nodiscard]] [[nodiscard]]
  bool FindEndOfCentralDirectoryOffset(
    const std::vector<char>& tailBytes,
    std::size_t* const outOffsetInTail
  )
  {
    if (outOffsetInTail == nullptr || tailBytes.size() < sizeof(std::uint32_t)) {
      return false;
    }

    for (std::size_t offset = tailBytes.size() - sizeof(std::uint32_t);; --offset) {
      if (
        static_cast<unsigned char>(tailBytes[offset + 0]) == 0x50 &&
        static_cast<unsigned char>(tailBytes[offset + 1]) == 0x4B &&
        static_cast<unsigned char>(tailBytes[offset + 2]) == 0x05 &&
        static_cast<unsigned char>(tailBytes[offset + 3]) == 0x06
      ) {
        *outOffsetInTail = offset;
        return true;
      }

      if (offset == 0) {
        break;
      }
    }

    return false;
  }

  [[nodiscard]]
  scfa::MemBuffer<const char> MakeConstMemBuffer(
    const std::shared_ptr<const char>& sharedData,
    const std::size_t byteCount
  )
  {
    if (!sharedData) {
      return {};
    }

    return scfa::MemBuffer<const char>(sharedData, byteCount);
  }

  [[nodiscard]]
  std::unique_ptr<scfa::Stream> OpenZipBackingStream(
    const fa::string& zipPath
  )
  {
    try {
      return std::make_unique<scfa::FileStream>(
        zipPath.c_str(), scfa::Stream::ModeReceive, 0x0Bu | scfa::FileStream::kShareDeleteAttribute, 0x1000
      );
    } catch (...) {
      return {};
    }
  }

  /**
   * Resolves and seeks one local-entry data payload offset for a central-directory
   * entry, caching the payload offset for later reads.
   */
  [[nodiscard]]
  bool ReadZipDirectory(
    scfa::Stream& stream,
    moho::CZipFileEntry& entry
  )
  {
    if (entry.mLocalHeaderOffset == kInvalidZipOffset) {
      return false;
    }

    if (entry.mCachedDataOffset != -1) {
      (void)stream.Seek(
        scfa::Stream::OriginBegin, static_cast<std::int64_t>(static_cast<std::uint32_t>(entry.mCachedDataOffset))
      );
      return true;
    }

    (void)stream.Seek(scfa::Stream::OriginBegin, static_cast<std::int64_t>(entry.mLocalHeaderOffset));

    moho::SZipLocalFileHeader localHeader{};
    const std::size_t signatureRead = stream.Read(&localHeader.mSignature, sizeof(localHeader.mSignature));
    if (signatureRead != sizeof(localHeader.mSignature) || localHeader.mSignature != kZipLocalFileHeaderMagic) {
      entry.mLocalHeaderOffset = kInvalidZipOffset;
      return false;
    }

    const std::size_t tailRead =
      stream.Read(&localHeader.mVersionNeeded, sizeof(localHeader) - sizeof(localHeader.mSignature));
    if (tailRead != sizeof(localHeader) - sizeof(localHeader.mSignature)) {
      entry.mLocalHeaderOffset = kInvalidZipOffset;
      return false;
    }

    const std::uint64_t skipSize = static_cast<std::uint64_t>(localHeader.mFileNameLength) +
      static_cast<std::uint64_t>(localHeader.mExtraFieldLength);
    const std::uint64_t dataOffset = stream.Seek(scfa::Stream::OriginCurr, static_cast<std::int64_t>(skipSize));
    // The cached lane stores the original 32-bit offset bits; -1 is reserved
    // for an uncached value. Values outside that range stay uncached.
    if (dataOffset < static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())) {
      const std::uint32_t cachedOffset = static_cast<std::uint32_t>(dataOffset);
      entry.mCachedDataOffset = std::bit_cast<std::int32_t>(cachedOffset);
    }
    return true;
  }

  // Added in our engine implementation: the lock ReadEntry holds for one entry, one of a
  // fixed set chosen by the entry's address (with no room for one per entry).
  [[nodiscard]] std::mutex& EntryLock(
    const void* const entry
  )
  {
    static std::mutex locks[64];
    return locks[(reinterpret_cast<std::uintptr_t>(entry) >> 4U) % 64U];
  }
} // namespace

// They hold whole numbers alone (platform/NanSign.h).
template <>
inline constexpr bool platform::kNoFloats<SZipCentralDirectoryFileHeader> = true;
template <>
inline constexpr bool platform::kNoFloats<SZipEndOfCentralDirectoryRecord> = true;

namespace moho
{
  /**
   * Opens one zip archive path, parses central-directory metadata, and builds
   * entry-index lookup state used by the runtime read APIs.
   */
  CZipFile::CZipFile(
    const scfa::StrArg sourcePath
  )
  {
    const char* const archivePath = sourcePath != nullptr ? sourcePath : "";
    mPath.assign_owned(archivePath);

    std::unique_ptr<scfa::Stream> zipStream = OpenZipBackingStream(mPath);
    if (zipStream == nullptr) {
      return;
    }

    const std::uint64_t fileSize = zipStream->VirtSeek(scfa::Stream::ModeReceive, scfa::Stream::OriginEnd, 0);
    mArchiveSize = fileSize;
    const std::size_t tailBytesToRead =
      static_cast<std::size_t>(std::min<std::uint64_t>(fileSize, kZipDirectoryScanTailLimit));
    const std::uint64_t tailStartOffset = fileSize - tailBytesToRead;
    (void)zipStream->VirtSeek(
      scfa::Stream::ModeReceive, scfa::Stream::OriginBegin, static_cast<std::int64_t>(tailStartOffset)
    );

    std::vector<char> tailBytes(tailBytesToRead);
    if (tailBytesToRead != 0) {
      (void)zipStream->Read(tailBytes.data(), tailBytesToRead);
    }

    std::size_t endOfCentralDirectoryOffsetInTail = 0;
    if (!FindEndOfCentralDirectoryOffset(tailBytes, &endOfCentralDirectoryOffsetInTail)) {
      scfa::Warnf("Unable to locate zip directory of '%s'", archivePath);
      return;
    }

    const std::uint64_t endOfCentralDirectoryAbsoluteOffset = tailStartOffset + endOfCentralDirectoryOffsetInTail;
    (void)zipStream->VirtSeek(
      scfa::Stream::ModeReceive,
      scfa::Stream::OriginBegin,
      static_cast<std::int64_t>(endOfCentralDirectoryAbsoluteOffset)
    );

    scfa::BinaryReader reader(zipStream.get());
    SZipEndOfCentralDirectoryRecord endOfCentralDirectory{};
    reader.ReadWithoutFloats(endOfCentralDirectory);
    if (endOfCentralDirectory.mSignature != kZipEndOfCentralDirectoryMagic) {
      scfa::Warnf("Unable to locate zip directory of '%s'", archivePath);
      return;
    }

    if (endOfCentralDirectory.mDiskNumber != 0 || endOfCentralDirectory.mDiskWithCentralDirectory != 0) {
      scfa::Warnf("(%s): Multi-part zips unsupported.", archivePath);
      return;
    }

    if (endOfCentralDirectory.mEntriesOnThisDisk != endOfCentralDirectory.mTotalEntries) {
      scfa::Warnf("Fault reading zip directory for '%s'", archivePath);
      return;
    }

    (void)zipStream->VirtSeek(
      scfa::Stream::ModeReceive,
      scfa::Stream::OriginBegin,
      static_cast<std::int64_t>(endOfCentralDirectory.mCentralDirectoryOffset)
    );

    // Added in our engine implementation: the directory in one read. Seeking past an entry's
    // extra field drops the stream's buffer, which made two system calls per entry. Anything
    // that doesn't walk cleanly goes the original way, entry by entry (also with /nozipbulk).
    std::vector<char> directoryBytes;
    const bool directoryRead = ReadWholeZipDirectory(
      *zipStream,
      endOfCentralDirectory.mCentralDirectoryOffset,
      endOfCentralDirectory.mCentralDirectorySize,
      endOfCentralDirectory.mTotalEntries,
      directoryBytes
    );
    std::size_t directoryCursor = 0U;

    mEntries.reserve(endOfCentralDirectory.mTotalEntries);
    for (std::uint32_t entryOrdinal = 0; entryOrdinal < endOfCentralDirectory.mTotalEntries; ++entryOrdinal) {
      SZipCentralDirectoryFileHeader directoryHeader{};
      if (directoryRead) {
        std::memcpy(&directoryHeader, directoryBytes.data() + directoryCursor, sizeof(directoryHeader));
        directoryCursor += sizeof(directoryHeader);
      } else {
        reader.ReadWithoutFloats(directoryHeader);
      }
      if (directoryHeader.mSignature != kZipCentralDirectoryFileHeaderMagic) {
        scfa::Warnf("Fault reading zip directory entry for '%s'", archivePath);
        break;
      }

      std::shared_ptr<CZipFileEntry> parsedEntry(new CZipFileEntry(), ZipFileEntrySharedDeleter{});
      parsedEntry->mGeneralPurposeFlags = directoryHeader.mGeneralPurposeFlags;
      parsedEntry->mCompressionMethod = directoryHeader.mCompressionMethod;
      parsedEntry->mDosDate = directoryHeader.mDosDate;
      parsedEntry->mDosTime = directoryHeader.mDosTime;
      parsedEntry->mCompressedSize = directoryHeader.mCompressedSize;
      parsedEntry->mUncompressedSize = directoryHeader.mUncompressedSize;
      parsedEntry->mLocalHeaderOffset = directoryHeader.mLocalHeaderOffset;
      parsedEntry->mCachedDataOffset = -1;

      if (directoryRead) {
        parsedEntry->mName.assign_owned(
          std::string_view(directoryBytes.data() + directoryCursor, directoryHeader.mFileNameLength)
        );
        directoryCursor += directoryHeader.mFileNameLength;
      } else if (directoryHeader.mFileNameLength != 0) {
        std::vector<char> fileNameBytes(directoryHeader.mFileNameLength);
        reader.ReadExactArray(fileNameBytes.data(), fileNameBytes.size());
        parsedEntry->mName.assign_owned(std::string_view(fileNameBytes.data(), fileNameBytes.size()));
      } else {
        parsedEntry->mName.clear();
      }

      const std::size_t trailingSkipSize = static_cast<std::size_t>(directoryHeader.mExtraFieldLength) +
        static_cast<std::size_t>(directoryHeader.mFileCommentLength);
      if (directoryRead) {
        directoryCursor += trailingSkipSize;
      } else if (trailingSkipSize != 0) {
        (void)zipStream->VirtSeek(
          scfa::Stream::ModeReceive, scfa::Stream::OriginCurr, static_cast<std::int64_t>(trailingSkipSize)
        );
      }

      if ((parsedEntry->mGeneralPurposeFlags & kZipDataDescriptorFlag) != 0) {
        scfa::Logf(
          "%s: local file header of %s has a data descriptor -- feature not supported, ignoring rest of file.",
          archivePath,
          parsedEntry->mName.c_str()
        );
        continue;
      }

      [[maybe_unused]] const std::uint32_t newEntryIndex = static_cast<std::uint32_t>(mEntries.size());
      SZipFileCachedEntry cachedEntry{};
      cachedEntry.mEntry = parsedEntry;
      mEntries.push_back(cachedEntry);
    }

    BuildEntryIndex(archivePath);
  }

  /**
   * Sorts the entries' indices by name.
   */
  void CZipFile::BuildEntryIndex(
    const char* const archivePath
  )
  {
    std::vector<std::uint32_t> sorted(mEntries.size());
    for (std::size_t index = 0; index < sorted.size(); ++index) {
      sorted[index] = static_cast<std::uint32_t>(index);
    }
    const ZipEntryNameLess less{};
    std::stable_sort(sorted.begin(), sorted.end(), [&](const std::uint32_t lhs, const std::uint32_t rhs) {
      return less(mEntries[lhs].mEntry->mName, mEntries[rhs].mEntry->mName);
    });

    mEntryByCanonicalPath.reserve(sorted.size());
    for (const std::uint32_t entryIndex : sorted) {
      const fa::string& name = mEntries[entryIndex].mEntry->mName;
      if (!mEntryByCanonicalPath.empty() && !less(mEntries[mEntryByCanonicalPath.back()].mEntry->mName, name)) {
        scfa::Logf("%s: repeating entries for %s.", archivePath, name.c_str());
        continue;
      }
      mEntryByCanonicalPath.push_back(entryIndex);
    }
  }

  /**
   * Releases map/vector-owned zip metadata and resets the owned path string.
   */
  CZipFile::~CZipFile()
  {
    // `mEntryByCanonicalPath`'s teardown is its destructor, which MSVC emits for
    // the member; only the two lanes with no destructor of their own are here.
    mEntries = fa::vector<SZipFileCachedEntry>();
    mPath.tidy(true, 0U);
  }

  [[nodiscard]]
  SZipFileCachedEntry& CZipFile::GetCachedEntryOrThrow(
    const std::uint32_t entryIndex,
    const char* const message
  ) const
  {
    if (entryIndex >= mEntries.size()) {
      throw std::range_error(message != nullptr ? message : "CZipFile entry index out of range");
    }

    return mEntries[entryIndex];
  }

  [[nodiscard]]
  const CZipFileEntry& CZipFile::GetEntryOrThrow(
    const std::uint32_t entryIndex,
    const char* const message
  ) const
  {
    const SZipFileCachedEntry& cachedEntry = GetCachedEntryOrThrow(entryIndex, message);
    if (!cachedEntry.mEntry) {
      throw std::range_error(message != nullptr ? message : "CZipFile entry index out of range");
    }

    return *cachedEntry.mEntry.get();
  }

  /**
   * Resolves one canonical zip entry name to entry index, or returns `0xFFFFFFFF`.
   */
  std::uint32_t CZipFile::FindFile(
    const fa::string& canonicalPath
  ) const
  {
    const ZipEntryNameLess less{};
    const auto matched = std::lower_bound(
      mEntryByCanonicalPath.begin(),
      mEntryByCanonicalPath.end(),
      canonicalPath,
      [&](const std::uint32_t entryIndex, const fa::string& name) {
      return less(mEntries[entryIndex].mEntry->mName, name);
    }
    );
    if (matched == mEntryByCanonicalPath.end() || less(canonicalPath, mEntries[*matched].mEntry->mName)) {
      return kInvalidEntryIndex;
    }
    return *matched;
  }

  /**
   * Opens one zip entry by canonical path as a memory-backed read stream.
   */
  fa::auto_ptr<scfa::Stream> CZipFile::OpenFile(
    const fa::string& canonicalPath
  ) const
  {
    const std::uint32_t entryIndex = FindFile(canonicalPath);
    if (entryIndex == kInvalidEntryIndex) {
      return fa::auto_ptr<scfa::Stream>();
    }

    return OpenEntry(entryIndex);
  }

  /**
   * Reads one zip entry by canonical path into immutable shared-memory bytes.
   */
  scfa::MemBuffer<const char> CZipFile::ReadFile(
    const fa::string& canonicalPath
  ) const
  {
    const std::uint32_t entryIndex = FindFile(canonicalPath);
    if (entryIndex == kInvalidEntryIndex) {
      return {};
    }

    return ReadEntry(entryIndex);
  }

  /**
   * Reads one zip entry by canonical path and returns a mutable byte copy.
   */
  scfa::MemBuffer<char> CZipFile::CopyFile(
    const fa::string& canonicalPath
  ) const
  {
    const std::uint32_t entryIndex = FindFile(canonicalPath);
    if (entryIndex == kInvalidEntryIndex) {
      return {};
    }

    return CopyEntry(entryIndex);
  }

  /**
   * Returns the canonical zip-entry name for one validated entry index.
   */
  const fa::string& CZipFile::GetEntryName(
    const std::uint32_t entryIndex
  ) const
  {
    return GetEntryOrThrow(entryIndex, "Index outside range in CZipFile::GetEntryName()").mName;
  }

  /**
   * Returns uncompressed byte size for one validated zip entry.
   */
  std::uint32_t CZipFile::GetEntrySize(
    const std::uint32_t entryIndex
  ) const
  {
    return GetEntryOrThrow(entryIndex, "Index outside range in CZipFile::GetEntrySize()").mUncompressedSize;
  }

  /**
   * Converts the entry DOS date/time pair into Win32 FILETIME.
   */
  FILETIME CZipFile::GetEntryLastModTime(
    const std::uint32_t entryIndex
  ) const
  {
    const CZipFileEntry& entry = GetEntryOrThrow(entryIndex, "Access outside range in CZipFile::GetEntryName()");
    FILETIME fileTime{};
    (void)::DosDateTimeToFileTime(entry.mDosDate, entry.mDosTime, &fileTime);
    return fileTime;
  }

  /**
   * Opens one zip entry by index as a memory-backed read stream.
   */
  fa::auto_ptr<scfa::Stream> CZipFile::OpenEntry(
    const std::uint32_t entryIndex
  ) const
  {
    (void)GetEntryOrThrow(entryIndex, "Index outside range in CZipFile::OpenEntry()");

    const scfa::MemBuffer<const char> entryBytes = ReadEntry(entryIndex);
    if (entryBytes.data() == nullptr) {
      return fa::auto_ptr<scfa::Stream>();
    }

    return fa::auto_ptr<scfa::Stream>(new scfa::MemBufferStream(entryBytes, static_cast<unsigned int>(-1)));
  }

  namespace
  {
#if SCFA_ARCH_X86
    bool gKeepEntryData = true;
#else
    bool gKeepEntryData = false;
#endif
    TConVar<bool> gTConVar_res_ZipKeepData(
      "res_ZipKeepData",
      "Keep every file decompressed from an archive for the whole session, as the original game does (1), or "
      "decompress a file again when it is read again (0).",
      &gKeepEntryData
    );

    bool res_ZipKeepOpen = true;
    TConVar<bool> gTConVar_res_ZipKeepOpen(
      "res_ZipKeepOpen",
      "A thread that is loading keeps each archive open between file reads (1, the default), or opens it for "
      "every file (0). Same bytes. /nozipkeepopen turns it off at startup.",
      &res_ZipKeepOpen
    );

    struct KeptArchive
    {
      std::string path;
      std::unique_ptr<scfa::Stream> stream;
    };

    thread_local std::vector<KeptArchive>* tKeptArchives = nullptr;

    /** This thread's open stream for `zipPath`, opened on first use; null outside a read scope. */
    [[nodiscard]] scfa::Stream* KeptArchiveStream(
      const fa::string& zipPath
    )
    {
      if (tKeptArchives == nullptr) {
        return nullptr;
      }
      const std::string_view path(zipPath.c_str());
      for (const KeptArchive& kept : *tKeptArchives) {
        if (kept.path == path) {
          return kept.stream.get();
        }
      }
      std::unique_ptr<scfa::Stream> stream = OpenZipBackingStream(zipPath);
      if (stream == nullptr) {
        return nullptr;
      }
      tKeptArchives->push_back(KeptArchive{std::string(path), std::move(stream)});
      return tKeptArchives->back().stream.get();
    }
  } // namespace

  CZipFileReadScope::CZipFileReadScope()
  {
    static const bool startupOff = CFG_GetArgOption("/nozipkeepopen", 0u, nullptr);
    if (res_ZipKeepOpen && !startupOff && tKeptArchives == nullptr) {
      tKeptArchives = new std::vector<KeptArchive>();
      mOwnsArchives = true;
    }
  }

  CZipFileReadScope::~CZipFileReadScope()
  {
    if (mOwnsArchives) {
      delete tKeptArchives;
      tKeptArchives = nullptr;
    }
  }

  void CZipFile::SetKeepEntryData(
    const bool keep
  ) noexcept
  {
    gKeepEntryData = keep;
  }

  /**
   * Reads one zip entry by index, inflating method-8 entries when needed, and
   * caches immutable bytes for later reads.
   */
  scfa::MemBuffer<const char> CZipFile::ReadEntry(
    const std::uint32_t entryIndex
  ) const
  {
    SZipFileCachedEntry& cachedEntry =
      GetCachedEntryOrThrow(entryIndex, "Index outside range in CZipFile::ReadEntry()");
    if (!cachedEntry.mEntry) {
      throw std::range_error("Index outside range in CZipFile::ReadEntry()");
    }

    CZipFileEntry& entry = *cachedEntry.mEntry.get();
    // Added in our engine implementation: an entry is read and cached by one thread at a time; a
    // second reader waits and takes the cached bytes.
    const std::lock_guard<std::mutex> entryGuard(EntryLock(&cachedEntry));
    if (cachedEntry.mData) {
      return MakeConstMemBuffer(cachedEntry.mData, static_cast<std::size_t>(entry.mUncompressedSize));
    }

    std::unique_ptr<scfa::Stream> openedStream;
    scfa::Stream* zipStream = KeptArchiveStream(mPath);
    if (zipStream == nullptr) {
      openedStream = OpenZipBackingStream(mPath);
      zipStream = openedStream.get();
    }
    if (zipStream == nullptr) {
      return {};
    }

    if (!ReadZipDirectory(*zipStream, entry)) {
      return {};
    }

    // Added in our engine implementation: the sizes are the archive's own words, so they are held against the
    // archive's size before memory is taken for them. A damaged entry reads as an empty one.
    const bool stored = entry.mCompressionMethod == kZipCompressionStored;
    // Deflate can't pack tighter than 1032 to 1.
    constexpr std::uint64_t kMaxDeflateRatio = 1032u;
    const std::uint64_t packedSize = stored ? entry.mUncompressedSize : entry.mCompressedSize;
    if (packedSize > mArchiveSize || (!stored && entry.mUncompressedSize > (packedSize + 1u) * kMaxDeflateRatio)) {
      scfa::Logf("%s(%s): the entry is damaged", mPath.c_str(), entry.mName.c_str());
      return {};
    }

    if (stored) {
      scfa::MemBuffer<char> uncompressedBytes = scfa::AllocMemBuffer(static_cast<std::size_t>(entry.mUncompressedSize));
      if (entry.mUncompressedSize != 0 && uncompressedBytes.data() == nullptr) {
        return {};
      }

      if (
        entry.mUncompressedSize != 0 &&
        zipStream->Read(uncompressedBytes.data(), static_cast<std::size_t>(entry.mUncompressedSize)) !=
          entry.mUncompressedSize
      ) {
        return {};
      }

      if (!gKeepEntryData) {
        return MakeConstMemBuffer(uncompressedBytes.mData, static_cast<std::size_t>(entry.mUncompressedSize));
      }
      cachedEntry.mData = uncompressedBytes.mData;
      return MakeConstMemBuffer(cachedEntry.mData, static_cast<std::size_t>(entry.mUncompressedSize));
    }

    if (entry.mCompressionMethod == kZipCompressionDeflated) {
      // One spare byte after the compressed data. The zlib that both
      // architectures link (issue #406) copes with input ending exactly on the
      // last compressed byte; zlib 1.1.4, which x86 linked from the 2.4.2 window library
      // before, answered Z_BUF_ERROR on entries ending on an unlucky bit
      // boundary. The byte stays: a valid raw stream stops at its own
      // end-of-stream marker and never reads it, so it costs nothing.
      constexpr std::size_t kInflateLookaheadSlack = 1u;

      scfa::MemBuffer<char> compressedBytes =
        scfa::AllocMemBuffer(static_cast<std::size_t>(entry.mCompressedSize) + kInflateLookaheadSlack);
      if (compressedBytes.data() == nullptr) {
        return {};
      }

      if (
        entry.mCompressedSize != 0 &&
        zipStream->Read(compressedBytes.data(), static_cast<std::size_t>(entry.mCompressedSize)) !=
          entry.mCompressedSize
      ) {
        return {};
      }
      compressedBytes.data()[entry.mCompressedSize] = '\0';

      scfa::MemBuffer<char> uncompressedBytes = scfa::AllocMemBuffer(static_cast<std::size_t>(entry.mUncompressedSize));
      if (entry.mUncompressedSize != 0 && uncompressedBytes.data() == nullptr) {
        return {};
      }

      z_stream inflateState{};
      inflateState.next_in = reinterpret_cast<Bytef*>(compressedBytes.data());
      inflateState.avail_in = static_cast<uInt>(entry.mCompressedSize + kInflateLookaheadSlack);
      inflateState.next_out = reinterpret_cast<Bytef*>(uncompressedBytes.data());
      inflateState.avail_out = static_cast<uInt>(entry.mUncompressedSize);

      if (inflateInit2(&inflateState, -15) != Z_OK) {
        scfa::Logf("%s(%s): inflateInit2 errors", mPath.c_str(), entry.mName.c_str());
        return {};
      }

      // A stream that ends early leaves the rest of the memory unwritten, so it counts as damaged too.
      const int inflateResult = inflate(&inflateState, Z_FINISH);
      if (inflateResult != Z_STREAM_END || inflateState.avail_out != 0) {
        scfa::Logf("%s(%s): inflate errors (err=%d)", mPath.c_str(), entry.mName.c_str(), inflateResult);
        (void)inflateEnd(&inflateState);
        return {};
      }

      (void)inflateEnd(&inflateState);
      if (!gKeepEntryData) {
        return MakeConstMemBuffer(uncompressedBytes.mData, static_cast<std::size_t>(entry.mUncompressedSize));
      }
      cachedEntry.mData = uncompressedBytes.mData;
      return MakeConstMemBuffer(cachedEntry.mData, static_cast<std::size_t>(entry.mUncompressedSize));
    }

    scfa::Logf(
      "%s(%s): unavailable compression method %d",
      mPath.c_str(),
      entry.mName.c_str(),
      static_cast<int>(entry.mCompressionMethod)
    );
    return {};
  }

  /**
   * Reads one zip entry by index and returns a mutable byte copy.
   */
  scfa::MemBuffer<char> CZipFile::CopyEntry(
    const std::uint32_t entryIndex
  ) const
  {
    const scfa::MemBuffer<const char> sourceBytes = ReadEntry(entryIndex);
    const std::size_t sourceSize = sourceBytes.Size();
    if (sourceBytes.data() == nullptr) {
      return {};
    }

    scfa::MemBuffer<char> copiedBytes = scfa::AllocMemBuffer(sourceSize);
    if (sourceSize != 0 && copiedBytes.data() == nullptr) {
      return {};
    }

    if (sourceSize != 0) {
      // Raw zip entry byte-blob copy between memory buffers.
      std::copy_n(sourceBytes.data(), sourceSize, copiedBytes.data());
    }
    return copiedBytes;
  }
} // namespace moho
