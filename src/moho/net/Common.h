// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>
#include "scfa/core/time/Timer.h"
#include "INetNATTraversalProvider.h"
#include "legacy/containers/String.h"
#include "legacy/containers/Vector.h"
#include "NetConstants.h"
#include "NetMessageRanges.h"
#include "NetTransportEnums.h"
#include "platform/Net.h"
#include "platform/Platform.h"

namespace scfa
{
  class BinaryReader;
  class Stream;
}

namespace moho
{
  class CD3DPrimBatcher;
  class INetConnector;
  struct SNetCommandArg;
  struct CHostManager;

  enum class ENetworkPlayerState : int32_t
  {
    kUnknown = 0,
    kConnecting = 1,
    kConnected = 2,
    kPending = 3,
    kWaitingJoin = 4,
    kEstablished = 5,
    kDisconnected = 6,
    _Last
  };

  /**
   * @param state
   * @param out
   * @return
   */
  void ENetworkPlayerStateToStr(ENetworkPlayerState state, fa::string& out);

  struct NetPacketTime
  {
    unsigned short mSource{0};
    scfa::time::Timer mTime;

    /**
     * Initializes packet timing lane with zeroed source id and reset timer.
     */
    NetPacketTime();
  };

  struct NetSpeeds
  {
    float vals[25]{};
    int mReserved0{0};
    int head{0};
    int tail{0};

    /**
     * Initializes fixed-size rolling sample ring state.
     */
    NetSpeeds();

    /**
     * Resets rolling sample ring cursors to empty state.
     */
    ~NetSpeeds();

    /**
     * Appends one sample to rolling ring and advances write head.
     */
    int Append(float sample) noexcept;

    /**
     * Computes median of current rolling samples.
     */
    float Median() const noexcept;

    /**
     * Computes median absolute deviation from `center`.
     */
    float Jitter(float center) const noexcept;
  };

  struct SSendStamp
  {
    uint32_t direction{0};        // 0 = outbound, 1 = inbound (producer callsites)
    uint32_t reserved0{0};        // carried in records; semantics unresolved
    uint64_t timestampUs{0};      // microsecond timestamp
    uint32_t payloadSizeBytes{0}; // packet/message payload size in bytes
    uint32_t reserved1{0};        // carried in records; semantics unresolved
  };

  struct SSendStampWindow
  {
    fa::vector<SSendStamp> items; // contiguous vector of copied stamps
    uint64_t windowDurationUs{0}; // (endTimeUs - startTimeUs)
    uint64_t windowEndTimeUs{0};  // end of requested window

    /** NOTE: Inlined */
    SSendStampWindow(uint64_t durationUs, uint64_t endTimeUs);

    /**
     * Returns current number of copied send-stamp records.
     */
    [[nodiscard]] uint32_t StampCount() const noexcept;

    /**
     * Ensures contiguous capacity for at least `count` copied stamps.
     */
    void ReserveStamps(uint32_t count);

    /**
     * Appends one copied send-stamp record to this view.
     */
    void AppendStamp(const SSendStamp& stamp);
  };

  struct SSendStampBuffer
  {
    static constexpr uint32_t cap = 4096;

    SSendStamp mDat[cap]{};
    uint32_t mOldestIndex{0};    // oldest readable stamp
    uint32_t mNextWriteIndex{0}; // next write slot

    /**
     * lower-bound in circular buffer, copy window into out
     */
    SSendStampWindow GetBetween(uint64_t endTimeUs, uint64_t startTimeUs);

    void Reset();

    uint32_t Push(int direction, LONGLONG timeUs, int payloadSizeBytes) noexcept;

    void Add(int direction, LONGLONG timeUs, int payloadSizeBytes);

    void Append(const SSendStamp* stamp);

    [[nodiscard]]
    bool empty() const noexcept;

    [[nodiscard]]
    uint32_t size() const noexcept;

    void push(const SSendStamp& s) noexcept;

    SSendStamp& Get(size_t logicalIndex) noexcept;

    /**
     * Advances the oldest readable ring slot by one modulo capacity.
     */
    void AdvanceOldestIndex() noexcept;

  private:
    /**
     * Place entry at `mNextWriteIndex` and advance by one (mod 4096).
     */
    uint32_t EmplaceAndAdvance(const SSendStamp& stamp) noexcept;
  };

  struct SBandwidthUsageSample
  {
    float outboundBytesPerSec{0.0f};
    float inboundBytesPerSec{0.0f};
  };

  struct SBandwidthUsageSeries
  {
    fa::vector<SBandwidthUsageSample> samples;

    /**
     * Returns the number of generated bandwidth samples.
     */
    [[nodiscard]] uint32_t SampleCount() const noexcept;

    /**
     * Resizes sample storage to `count`, zero-initializing new lanes.
     */
    void ResizeSamples(uint32_t count);

    /**
     * Alias lane for `ResizeSamples`.
     */
    void EnsureSampleCount(uint32_t count);
  };

  /**
   * Builds rolling in/out byte-rate samples from send-stamp events over the
   * requested time range and applies a 3-point smoothing pass.
   */
  void NET_BuildBandwidthUsageSeries(
    SBandwidthUsageSeries& outSeries,
    const SSendStampWindow& stamps,
    int sampleCount,
    uint64_t rangeStartUs,
    uint64_t rangeEndUs,
    uint64_t averagingWindowUs
  );

  /**
   * Renders one outbound/inbound bandwidth series pair as two connected line
   * strips in screen space.
   */
  void REN_DrawBandwidthUsageLinePair(
    CD3DPrimBatcher& primBatcher,
    const SBandwidthUsageSeries& series,
    std::int32_t xOffset,
    std::int32_t yBase,
    float yScale,
    std::uint32_t inboundColor,
    std::uint32_t outboundColor
  );

  /**
   * Shared launcher link socket decode lane:
   * Reads one uint32 length followed by exact payload bytes.
   */
  [[nodiscard]] fa::string NET_ReadLengthPrefixedArgPayload(scfa::BinaryReader& reader);

  /**
   * Shared launcher link socket decode lane:
   * Decodes one wire argument (num/string/data) from stream payload.
   */
  [[nodiscard]] SNetCommandArg NET_DecodeSocketArg(scfa::BinaryReader& reader);

  /**
   * Added in our engine implementation: one launcher link command as GPGNet carries it over its socket: the name's
   * length and bytes, the argument count, then each argument as a type byte and its value (little-endian).
   */
  [[nodiscard]] fa::string NET_EncodeSocketCommand(const char* name, const fa::vector<SNetCommandArg>& args);

  /**
   * Added in our engine implementation: reads one GPGNet command from `stream`. False when the stream ends cleanly
   * before a command starts; throws when it ends inside one or an argument's type is unknown.
   */
  [[nodiscard]] bool NET_ReadSocketCommand(scfa::Stream& stream, fa::string& name, fa::vector<SNetCommandArg>& args);

  bool NET_Init();

  CHostManager* NET_GetHostManager();

  fa::string NET_GetHostName(u_long address);

  /**
   * Render getnameinfo/gai/WSA error to string for logs.
   *
   * @return
   */
  const char* NET_GetWinsockErrorString() noexcept;

  /**
   * uint32_t
   *
   * Formats host-order IPv4 as "A.B.C.D".
   */
  fa::string NET_GetDottedOctetFromUInt32(uint32_t number);

  /**
   * Splits dotted IPv4 text by '.' and folds tokens using (acc << 8) | atoi(token).
   */
  uint32_t NET_GetUInt32FromDottedOcted(const fa::string& host);

  /**
   * Resolves "host[:port]" through getaddrinfo(AF_INET) and returns host-order address/port.
   */
  bool NET_GetAddrInfo(const char* str, u_short defaultPort, bool isTcp, u_long& address, u_short& port);

  /**
   * Added in our engine implementation (a test hook, unset for players): SCFA_NET_LOCAL_ADDRESS=a.b.c.d puts the
   * lobby's UDP connector and the LAN discovery sockets on that one address instead of every address.
   */
  [[nodiscard]] std::uint32_t NET_TestLocalAddress();

  /**
   * Parses "None"/"TCP"/"UDP" (case-insensitive) into `ENetProtocolType`,
   * otherwise throws `std::domain_error`.
   */
  ENetProtocolType NET_ProtocolFromString(const char* str);

  /**
   * Startup-owned protocol name vector backing protocol-list helper lanes.
   */
  extern fa::vector<fa::string> sProtocols;

  /**
   * Converts `ENetProtocolType` to `"None"`, `"TCP"`, or `"UDP"`, otherwise
   * throws `std::domain_error`.
   */
  fa::string NET_GetProtocolName(ENetProtocolType protocol);

  /**
   * Creates a non-blocking UDP connector bound to `port`, or returns null on
   * socket/ioctl/bind/allocation failure.
   */
  INetConnector* NET_MakeUDPConnector(u_short port, std::weak_ptr<INetNATTraversalProvider> prov);

  /**
   * Added in our engine implementation: whether a UDP connector is open in this process, as one is in a lobby or a game
   * with other computers. One played alone has none.
   */
  [[nodiscard]] bool NET_UDPConnectorOpen() noexcept;

  /**
   * Creates non-blocking TCP listening connector bound to `port`.
   */
  INetConnector* NET_MakeTCPConnector(u_short port);
} // namespace moho
