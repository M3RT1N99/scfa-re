// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "CNetUDPConnector.h"

#include "moho/net/NetPeerTransport.h"
#include "remote/net/Datagram.h"
#include "scfa/core/profiling/Profiler.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <new>

#include "legacy/thread/Mutex.h"
#include "legacy/thread/Thread.h"
#include "scfa/core/containers/String.h"
#include "scfa/core/utils/Global.h"
#include "scfa/core/utils/Logging.h"
#include "INetNATTraversalProvider.h"
#include "moho/containers/TDatList.h"
#include "moho/core/Thread.h"
#include "NetConVars.h"
using namespace moho;

namespace
{
  /*
   * Copies NAT traversal provider weak pointer only when the provider still has
   * a live strong-reference count.
   *
   * boost's `weak_ptr` copy, which takes `px` through `lock()` so a dead pointee isn't copied. Callers lock
   * `mNatTraversalProvider` directly, which gives the same empty result once the provider is gone.
   */

  // Added in our engine implementation: NET_UDPConnectorOpen's count.
  std::atomic<int> gOpenConnectors{0};
} // namespace

bool moho::NET_UDPConnectorOpen() noexcept
{
  return gOpenConnectors.load() > 0;
}

/**
 * Returns UDP transport protocol tag for this connector implementation.
 */
ENetProtocolType CNetUDPConnector::GetProtocol()
{
  return ENetProtocolType::kUdp;
}

/**
 * Signals this connector's socket wake event.
 */
bool CNetUDPConnector::SignalSocketEvent() noexcept
{
  return platform::net::SignalSocketEvent(event_);
}

/**
 * Relinks a connection's intrusive node to the front of connector list.
 */
CNetUDPConnection& CNetUDPConnector::RelinkConnectionToFront(
  CNetUDPConnection& connection
) noexcept
{
  mConnections.push_front(&connection);
  return connection;
}

/**
 * Releases connector-owned queues, packet pool, diagnostics stream, and
 * network/socket resources.
 */
CNetUDPConnector::~CNetUDPConnector()
{
  // Added in our engine implementation (issue #232): before anything else, so
  // no transport delivers into a connector being destroyed.
  NET_ForgetPeerTransports(this);

  while (mPacketList.mNext != &mPacketList) {
    delete static_cast<SNetPacket*>(mPacketList.mNext);
  }

  if (socket_ != platform::net::kInvalidSocket)
    platform::net::CloseSocket(socket_);

  if (event_ != nullptr) {
    platform::net::CloseSocketEvent(event_);
  }

  if (mPacketLogFile) {
    fclose(mPacketLogFile);
  }

  // SendStamp buffer cleanup
  mSendStampBuffer.Reset();

  // Clear receive queues
  mInboundTraversalPackets.clear();
  mOutboundPackets.clear();

  // `mPacketList` and `mConnections` unlink in their own destructors.

  // Release weak_ptr to NAT traversal provider
  mNatTraversalProvider.reset();

  --gOpenConnectors;
}

/**
 * Initializes UDP connector runtime state, arms socket events, starts worker
 * thread (`Entry`), and registers NAT traversal handler with provider.
 */
CNetUDPConnector::CNetUDPConnector(
  platform::net::Socket sock,
  std::weak_ptr<INetNATTraversalProvider>& prov
)
  : lock_{}
  , socket_{sock}
  , event_{platform::net::CreateSocketEvent()}
  , mNatTraversalProvider{prov}
  , mConnections{}
  , mPacketList{}
  , mPacketPoolSize{0}
  , mTimeBaseUs{0}
  , mTimer{}
  , mCurrentTimeUs{0}
  , mClosed{false}
  , mIsPulling{false}
  , mOutboundPackets{}
  , mInboundTraversalPackets{}
  , mSelectedEvent{nullptr}
  , mSendStampBuffer{}
  , mPacketLogFile{nullptr}
  , mTailPadding{0}
{
  FILETIME systemTime{};
  ::GetSystemTimeAsFileTime(&systemTime);
  ULARGE_INTEGER ticks{};
  ticks.LowPart = systemTime.dwLowDateTime;
  ticks.HighPart = systemTime.dwHighDateTime;
  mTimeBaseUs = static_cast<int64_t>(ticks.QuadPart / 10ULL);

  // The worker thread holds the connector's last owner, whose shared_ptr deletes the connector through the deleting
  // destructor, and whose Entry takes a copy by value and releases it on its way out (FAF's patch of Entry does the
  // same). So once Destroy has let the connections go and the thread has ended, the connector is deleted and its
  // socket closed. The NAT provider keeps a weak copy (SetTraversalHandler).
  // Added in our engine implementation: a thread that does not start throws out of this constructor. Its unwinding
  // runs only the members' destructors and the new-expression frees the memory, so the owner deletes nothing until
  // the thread has started. The socket and the event stay open on that path, as they did when the owner deleted
  // nothing.
  const auto threadStarted = std::make_shared<std::atomic<bool>>(false);
  std::shared_ptr<CNetUDPConnector> selfOwner(this, [threadStarted](CNetUDPConnector* const connector) {
    if (threadStarted->load()) {
      delete connector;
    }
  });
  {
    fa::recursive_mutex::scoped_lock lock{lock_};

    if (event_ != nullptr) { // WSA_INVALID_EVENT
      platform::net::SelectSocketEvents(socket_, event_, platform::net::kEventRead | platform::net::kEventWrite);
    }

    fa::thread([selfOwner]() {
      selfOwner->Entry();
    });
    threadStarted->store(true);
  }
  ++gOpenConnectors; // only now: a constructor that threw has no destructor to count it out again

  const auto natProviderWeak = mNatTraversalProvider;
  if (const auto natProvider = natProviderWeak.lock()) {
    std::shared_ptr<INetNATTraversalHandler> natHandler = std::static_pointer_cast<INetNATTraversalHandler>(selfOwner);
    const int port = GetLocalPort();
    natProvider->SetTraversalHandler(port, &natHandler);
  }
}

/**
 * Clears NAT provider handler, schedules all connections for destroy, and
 * signals connector worker loop to stop.
 */
void CNetUDPConnector::Destroy()
{
  const auto natProviderWeak = mNatTraversalProvider;
  if (const auto natProvider = natProviderWeak.lock()) {
    std::shared_ptr<INetNATTraversalHandler> nullHandler{};
    const int port = GetLocalPort();
    natProvider->SetTraversalHandler(port, &nullHandler);
  }

  fa::recursive_mutex::scoped_lock lock{lock_};
  mNatTraversalProvider.reset();
  for (auto* conn : mConnections.owners()) {
    conn->ScheduleDestroy();
  }

  mClosed = true;
  SignalSocketEvent();
}

/**
 * Returns local UDP socket port in host byte-order.
 */
u_short CNetUDPConnector::GetLocalPort()
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  sockaddr_in sa{};
  platform::net::GetLocalAddress(socket_, &sa);
  return ntohs(sa.sin_port);
}

/**
 * Finds/updates existing connection state for a remote endpoint or allocates a
 * new outgoing connection in connecting state.
 */
CNetUDPConnection* CNetUDPConnector::Connect(
  const u_long address,
  const u_short port
)
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  SignalSocketEvent();

  for (auto* conn : mConnections.owners()) {
    // Match by address/port
    if (conn->GetAddr() != address || conn->GetPort() != port) {
      continue;
    }

    switch (conn->mState) {
    case kNetStatePending: // 0 -> 2
      if (conn->IsDestroyScheduled()) {
        // Rejected by the lobby's accept loop (a peer's CONNECT that beat the
        // host's word about it): the connector deletes it on its next pass,
        // so handing it out would leave the caller a dangling pointer.
        conn->mState = kNetStateErrored;
        break;
      }
      conn->mState = kNetStateAnswering;
      return conn;

    case kNetStateConnecting:   // 1 -> 5
    case kNetStateAnswering:    // 2 -> 5
    case kNetStateEstablishing: // 3 -> 5
    case kNetStateTimedOut:     // 4 -> 5
      // Replace it like any other live connection.
      conn->mState = kNetStateErrored;
      break;

    case kNetStateErrored: // 5 -> keep scanning
      break;

    default:
      SCFA_ASSERT_UNREACHABLE()
      break;
    }
  }

  auto* const conn = new (std::nothrow) CNetUDPConnection(*this, address, port, kNetStateConnecting);
  return conn;
}

/**
 * Finds first pending, non-destroy-scheduled endpoint for accept/reject flow.
 */
bool CNetUDPConnector::FindNextAddress(
  u_long& outAddress,
  u_short& outPort
)
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  for (auto* connection : mConnections.owners()) {
    if (connection->GetConnectionState() == kNetStatePending && !connection->IsDestroyScheduled()) {
      outAddress = connection->GetAddr();
      outPort = connection->GetPort();
      return true;
    }
  }
  return false;
}

/**
 * Thin wrapper around `Connect(address,port)` used by accept flow.
 */
INetConnection* CNetUDPConnector::Accept(
  const u_long address,
  const u_short port
)
{
  return Connect(address, port);
}

/**
 * Marks matching pending connection for destroy.
 */
void CNetUDPConnector::Reject(
  const u_long address,
  const u_short port
)
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  for (auto* connection : mConnections.owners()) {
    if (
      connection->GetAddr() == address && connection->GetPort() == port &&
      connection->GetConnectionState() == kNetStatePending && !connection->IsDestroyScheduled()
    ) {
      connection->ScheduleDestroy();
    }
  }
}

/**
 * Drains queued NAT-traversal packets to provider callbacks, flushes connector
 * input queues, then dispatches connection input events.
 */
void CNetUDPConnector::Pull()
{
  {
    fa::recursive_mutex::scoped_lock lock{lock_};
    mIsPulling = true;

    if (!mInboundTraversalPackets.empty()) {
      const auto natProvider = mNatTraversalProvider.lock();

      while (!mInboundTraversalPackets.empty()) {
        const auto [packet, address, port] = mInboundTraversalPackets.front();
        mInboundTraversalPackets.pop_front();

        if (natProvider) {
          const auto* payload = static_cast<const char*>(packet->GetPayload());
          const int payloadBytes = (packet->mSize > 0) ? (packet->mSize - 1) : 0;
          lock.unlock();
          natProvider->ReceivePacket(address, port, payload + 1, payloadBytes);
          lock.lock();
        }

        DisposePacket(packet);
      }
    }

    // FA snapshots `next` before potential delete in this loop body.
    for (auto* connection : mConnections.owners_safe()) {
      if (connection->IsDestroyedFlagSet()) {
        delete (connection);
      } else {
        connection->FlushInput();
      }
    }
  }

  for (auto* conn : mConnections.owners()) {
    conn->DispatchFromInput();
  }

  // Added in our engine implementation: under the lock.
  fa::recursive_mutex::scoped_lock lock{lock_};
  mIsPulling = false;
  if (mClosed) {
    SignalSocketEvent();
  }
}

/**
 * Flushes per-connection output and signals connector event if any data became
 * send-ready.
 */
void CNetUDPConnector::Push()
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  bool didFlush = false;
  for (auto* conn : mConnections.owners()) {
    if (conn->FlushOutput()) {
      didFlush = true;
    }
  }

  if (didFlush) {
    SignalSocketEvent();
  }
}

/**
 * Installs optional external wake event and pokes connector event loop.
 */
void CNetUDPConnector::SelectEvent(
  const HANDLE ev
)
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  mSelectedEvent = ev;
  SignalSocketEvent();
}

/**
 * Logs connector-level diagnostics and emits per-connection debug state.
 */
void CNetUDPConnector::Debug()
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  scfa::Logf("CNetUDPConnector %p:", static_cast<const void*>(this));
  scfa::Logf("  local port=%d", GetLocalPort());
  scfa::Logf("  packet pool used=%d", mPacketPoolSize);
  for (auto* connection : mConnections.owners()) {
    connection->Debug();
  }
}

/**
 * Returns a snapshot view of send/recv stamps from `since` milliseconds up to current connector time.
 */
SSendStampWindow CNetUDPConnector::SnapshotSendStamps(
  const int32_t since
)
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  const uint64_t endTimeUs = static_cast<uint64_t>(GetTime());
  const uint64_t startTimeUs = static_cast<uint64_t>(1000LL * since);
  return mSendStampBuffer.GetBetween(endTimeUs, startTimeUs);
}

/**
 * Returns monotonic microsecond timestamp anchored to ctor FILETIME baseline.
 */
int64_t CNetUDPConnector::GetTime()
{
  const auto cur = mTimer.ElapsedMicroseconds();
  const auto add = mTimeBaseUs + cur;
  if (add > mCurrentTimeUs) {
    mCurrentTimeUs = add;
  } else {
    ++mCurrentTimeUs;
  }
  return mCurrentTimeUs;
}

/**
 * Chooses lower non-`-1` timeout, treating `-1` as infinity.
 */
int32_t CNetUDPConnector::ChooseTimeout(
  const int32_t current,
  const int32_t choice
)
{
  if (current == -1 || (choice != -1 && choice < current)) {
    return choice;
  }
  return current;
}

/**
 * Drains readable UDP datagrams, validates packet framing, dispatches packet
 * handlers by type, and recycles unconsumed packet storage into pool.
 */
void CNetUDPConnector::ReceiveData()
{
  SCFA_PROFILE_ZONE_NAMED("CNetUDPConnector::ReceiveData");
  TDatList<SNetPacket, void> acquiredPackets{};

  // Every packet of the batch stays allocated until the batch ends, so a
  // sender outpacing this loop would grow it without bound. Stop after a
  // batch: `recvfrom` leaves the socket event armed while data remains, and
  // `Entry` comes straight back after `SendData`.
  for (std::size_t datagrams = 0; datagrams < kMaxDatagramsPerReceive; ++datagrams) {
    SNetPacket* packet = NewPacket();
    if (!packet) {
      break;
    }

    packet->ListLinkBefore(&acquiredPackets);

    sockaddr_in from{};
    const int n = platform::net::RecvFrom(socket_, static_cast<char*>(packet->GetPayload()), 512, &from);

    if (n < 0) {
      const int lastErr = platform::net::LastError();
      if (lastErr != platform::net::error::kWouldBlock && net_DebugLevel) {
        const char* es = NET_GetWinsockErrorString();
        scfa::Logf("CNetUDPConnector<%hu>::ReceiveData(): recvfrom() failed: %s", GetLocalPort(), es);
      }
      break;
    }

    HandleReceivedDatagram(packet, n, ntohl(static_cast<uint32_t>(from.sin_addr.s_addr)), ntohs(from.sin_port));
  }

  // Added in our engine implementation (issue #232): datagrams in-process
  // transports received for this connector, through the same path as the
  // socket's.
  if (NET_PeerTransportsActive()) {
    std::vector<SNetDeliveredDatagram> delivered;
    NET_TakeDeliveredDatagrams(this, delivered);
    for (const SNetDeliveredDatagram& d : delivered) {
      // Added in our engine implementation (net_GameChannel): a game channel datagram goes to its connection
      // whole, not through a shipped packet's 512 bytes.
      if (!d.bytes.empty() && d.bytes[0] == scfa::remote::net::kDatagramTag) {
        for (auto* connection : mConnections.owners()) {
          if (
            connection->GetAddr() == d.addrHost && connection->GetPort() == d.portHost &&
            connection->IsBeforeErroredState()
          ) {
            connection->ProcessGameChannelDatagram(d.bytes.data(), d.bytes.size());
            break;
          }
        }
        continue;
      }
      SNetPacket* packet = NewPacket();
      if (!packet) {
        break;
      }
      packet->ListLinkBefore(&acquiredPackets);
      const int n = static_cast<int>(d.bytes.size() < 512 ? d.bytes.size() : 512);
      std::memcpy(packet->GetPayload(), d.bytes.data(), static_cast<std::size_t>(n));
      HandleReceivedDatagram(packet, n, d.addrHost, d.portHost);
    }
  }

  while (!acquiredPackets.empty()) {
    SNetPacket* packet = acquiredPackets.ListGetNext();
    packet->ListUnlink();
    DisposePacket(packet);
  }
}

/**
 * Added in our engine implementation (issue #232): the per-datagram half of ReceiveData, unchanged, so datagrams from
 * in-process transports take the same path as the socket's. `packet` is linked into the caller's batch.
 */
void CNetUDPConnector::HandleReceivedDatagram(
  SNetPacket* const packet,
  const int n,
  const uint32_t addrHost,
  const uint16_t portHost
)
{
  packet->mSize = n;
  const int64_t timeNow = GetTime();
  packet->mSentTime = timeNow;
  mSendStampBuffer.Push(1, timeNow, n);

  if (net_LogPackets) {
    LogPacket(1, timeNow, addrHost, portHost, &packet->header.mType, n);
  }

  if (net_DebugLevel >= 2) {
    const fa::string packetString = packet->ToString();
    const fa::string hostString = NET_GetHostName(addrHost);
    const fa::string timeString = scfa::FileTimeToString(timeNow);
    scfa::Debugf(
      "%s:                     recv %s:%hu, %s", timeString.c_str(), hostString.c_str(), portHost, packetString.c_str()
    );
  }

  if (n > 0 && packet->header.mType == PT_NATTraversal) {
    // Only `Pull` drains this queue, and the game thread may not call it
    // for a while (loading); past the cap the packet is recycled unread.
    if (mNatTraversalProvider.lock() && mInboundTraversalPackets.size() < kMaxQueuedTraversalPackets) {
      packet->ListUnlink();
      mInboundTraversalPackets.push_back({packet, addrHost, portHost});
      if (mSelectedEvent) {
        SetEvent(mSelectedEvent);
      }
    }
    return;
  }

  if (static_cast<unsigned>(n) < 15U) {
    if (net_DebugLevel) {
      const fa::string host = NET_GetHostName(addrHost);
      scfa::Logf(
        "CNetUDPConnector<%hu>::ReceiveData(): ignoring short (%d bytes) packet from %s:%hu",
        GetLocalPort(),
        n,
        host.c_str(),
        portHost
      );
    }
    return;
  }

  if (packet->header.mType < PT_NumTypes) {
    const int expected = static_cast<int>(packet->header.mPayloadLength) + kNetPacketHeaderSize;
    if (n != expected) {
      if (net_DebugLevel) {
        const fa::string host = NET_GetHostName(addrHost);
        scfa::Logf(
          "CNetUDPConnector<%hu>::ReceiveData(): ignoring packet with payload length mismatch "
          "(got %d, header says %d) from %s:%hu",
          GetLocalPort(),
          n,
          packet->header.mPayloadLength,
          host.c_str(),
          portHost
        );
      }
      return;
    }

    if (packet->header.mType == PT_Connect) {
      ProcessConnect(packet, addrHost, portHost);
      return;
    }

    CNetUDPConnection* target = nullptr;
    for (auto* connection : mConnections.owners()) {
      if (
        connection->GetAddr() == addrHost && connection->GetPort() == portHost && connection->IsBeforeErroredState()
      ) {
        target = connection;
        break;
      }
    }

    if (!target) {
      if (net_DebugLevel) {
        const fa::string host = NET_GetHostName(addrHost);
        scfa::Logf(
          "CNetUDPConnector<%hu>::ReceiveData(): ignoring packet of type %d from unknown host %s:%hu",
          GetLocalPort(),
          packet->header.mType,
          host.c_str(),
          portHost
        );
      }
      return;
    }

    switch (packet->header.mType) {
    case PT_Answer:
      target->ProcessAnswer(packet);
      break;
    case PT_Data:
      target->ProcessData(packet);
      break;
    case PT_Ack:
      target->ProcessAck(packet);
      break;
    case PT_KeepAlive:
      target->ProcessKeepAlive(packet);
      break;
    case PT_Goodbye:
      target->ProcessGoodbye(packet);
      break;
    default:
      if (net_DebugLevel) {
        const fa::string host = NET_GetHostName(addrHost);
        scfa::Logf(
          "CNetUDPConnector<%hu>::ReceiveData(): ignoring unimplemented packet of type %d from %s:%hu",
          GetLocalPort(),
          packet->header.mType,
          host.c_str(),
          portHost
        );
      }
      break;
    }
  } else {
    if (net_DebugLevel) {
      const fa::string host = NET_GetHostName(addrHost);
      scfa::Logf(
        "CNetUDPConnector<%hu>::ReceiveData(): ignoring unknown packet type (%d) from %s:%hu",
        GetLocalPort(),
        packet->header.mType,
        host.c_str(),
        portHost
      );
    }
  }
}

/**
 * Added in our engine implementation (issue #232): wakes the connector's thread
 * for datagrams an in-process transport queued.
 */
void CNetUDPConnector::SignalPeerTransportDelivery() noexcept
{
  SignalSocketEvent();
}

/**
 * Validates incoming CONNECT packet, routes it to an existing candidate
 * connection, or creates a new pending connection when needed.
 */
void CNetUDPConnector::ProcessConnect(
  const SNetPacket* packet,
  const u_long address,
  const u_short port
)
{
  if (packet->mSize != kNetPacketHeaderSize + sizeof(SPacketBodyConnect)) {
    if (net_DebugLevel) {
      const auto host = NET_GetHostName(address);
      scfa::Logf(
        "CNetUDPConnector<%hu>::ProcessConnect(): ignoring wrong length CONNECT (got %d bytes, required %d) from %s:%d",
        GetLocalPort(),
        packet->mSize,
        60,
        host.c_str(),
        port
      );
    }
    return;
  }

  const auto& connectPacket = packet->As<SPacketBodyConnect>();

  if (connectPacket.protocol != ENetProtocolType::kUdp) {
    if (net_DebugLevel) {
      const auto host = NET_GetHostName(address);
      scfa::Logf(
        "CNetUDPConnector<%hu>::ProcessConnect(): ignoring connect with wrong protocol (got %d, required %d) from "
        "%s:%d",
        GetLocalPort(),
        connectPacket.protocol,
        2,
        host.c_str(),
        port
      );
    }
    return;
  }

  int pendingConnections = 0;
  for (auto* connection : mConnections.owners()) {
    if (
      connection->GetAddr() == address && connection->GetPort() == port && connection->IsBeforeErroredState() &&
      connection->ProcessConnect(packet)
    ) {
      return;
    }
    if (connection->GetConnectionState() == kNetStatePending && !connection->IsDestroyScheduled()) {
      ++pendingConnections;
    }
  }

  if (mClosed) {
    return;
  }

  // Anyone who can reach the port makes a pending connection per source
  // address, at ~200KB each with deflate. Only the lobby's accept loop
  // drains them, and nothing does once the game runs.
  if (pendingConnections >= kMaxPendingUdpConnections) {
    if (net_DebugLevel) {
      const auto host = NET_GetHostName(address);
      scfa::Logf(
        "CNetUDPConnector<%hu>::ProcessConnect(): ignoring CONNECT from %s:%d, %d connections already pending",
        GetLocalPort(),
        host.c_str(),
        port,
        pendingConnections
      );
    }
    return;
  }

  auto* const newConnection = new (std::nothrow) CNetUDPConnection(*this, address, port, kNetStatePending);
  if (!newConnection) {
    return;
  }

  newConnection->ProcessConnect(packet);
  if (mSelectedEvent) {
    SetEvent(mSelectedEvent);
  }
}

/**
 * Appends packet-log records (`.pktlog`) with lazy file-open, 16-byte record
 * headers, and optional incoming/outgoing direction flag.
 */
void CNetUDPConnector::LogPacket(
  const int direction,
  const std::int64_t timestampUs,
  const std::uint32_t addressHost,
  const std::uint16_t portHost,
  const void* payload,
  const int payloadLen
)
{
  if (!net_LogPackets) {
    return;
  }

  // Lazy open
  if (!mPacketLogFile) {
#if SCFA_PLATFORM_WINDOWS
    char* temp = nullptr;
    size_t tempLen = 0;
    if (_dupenv_s(&temp, &tempLen, "TEMP") != 0 || temp == nullptr) {
      net_LogPackets = 0;
      scfa::Logf("NET: Can't find a place for the packet log -- %%TEMP%% not set!");
      return;
    }
#else
    // Added in our engine implementation (issue #259): POSIX has no %TEMP%; the log goes
    // to $TMPDIR, or /tmp.
    const char* const tmpDir = std::getenv("TMPDIR");
    char* temp = ::strdup(tmpDir != nullptr && tmpDir[0] != '\0' ? tmpDir : "/tmp");
    if (temp == nullptr) {
      net_LogPackets = 0;
      return;
    }
#endif

    char host[260] = {};
    if (gethostname(host, sizeof(host) - 1) == -1) {
      free(temp);
      net_LogPackets = 0;
      scfa::Logf("NET: Can't determine a name for the packet log - gethostname() failed.");
      return;
    }

    const unsigned localPort = GetLocalPort();
#if SCFA_PLATFORM_WINDOWS
    const fa::string path = scfa::STR_Printf("%s\\%s-%u.pktlog", temp, host, localPort);
#else
    const fa::string path = scfa::STR_Printf("%s/%s-%u.pktlog", temp, host, localPort);
#endif

    const int openError = fopen_s(&mPacketLogFile, path.c_str(), "ab"); // errno_t
    if (openError != 0 || !mPacketLogFile) {
      free(temp);
      net_LogPackets = 0;
      scfa::Logf("NET: can\'t open packet log \"%s\" for logging.", path.c_str());
      return;
    }
    free(temp);

    scfa::Logf("NET: Packet log \"%s\" active.", path.c_str());

    // Write 16-byte "start" record: {timestamp_us, time64(0), 0, 0}
    PacketLogRecord start;
    start.timestamp_us = timestampUs;
    start.addr = static_cast<std::uint32_t>(_time64(nullptr)); // time64(0)
    start.len_flags = 0;
    start.port = 0;
    std::fwrite(&start, sizeof(start), 1, mPacketLogFile);
  }

  // Record header
  PacketLogRecord rec;
  rec.timestamp_us = timestampUs;
  rec.addr = addressHost;
  rec.len_flags = static_cast<std::uint16_t>(payloadLen & 0x7FFF);
  if (direction == 1) {
    rec.len_flags |= 0x8000; // incoming flag
  }
  rec.port = portHost;

  // Write header + payload
  std::fwrite(&rec, sizeof(rec), 1, mPacketLogFile);
  std::fwrite(payload, 1, static_cast<size_t>(payloadLen), mPacketLogFile);
}

/**
 * Returns packet storage to pool (cap 20) or frees it when the pool is full.
 */
void CNetUDPConnector::DisposePacket(
  SNetPacket* packet
)
{
  if (!packet) {
    return;
  }

  if (mPacketPoolSize >= kReceiveUdpPacketPoolSize) {
    packet->ListUnlink();
    operator delete(packet);
  } else {
    packet->ListLinkBefore(&mPacketList);
    ++mPacketPoolSize;
  }
}

/**
 * Resets message payload buffer and writes NAT traversal packet-type byte (8).
 */
void CNetUDPConnector::PrepareTraversalMessage(
  CMessage* msg
)
{
  msg->mBuff.Clear();
  // FastVectorN::Append signature is legacy non-const `T&`.
  char marker = static_cast<char>(PT_NATTraversal);
  msg->mBuff.Append(marker);
}

/**
 * Queues NAT traversal payload for UDP send, reusing packet-pool storage when
 * available, then signals connector event.
 */
void CNetUDPConnector::ReceivePacket(
  const u_long address,
  const u_short port,
  const char* dat,
  size_t size
)
{
  fa::recursive_mutex::scoped_lock lock{lock_};
  if (size > kPacketMaxSize) {
    scfa::Logf("Shortening NAT traversal packet from %d to %d bytes", size, kPacketMaxSize);
    size = kPacketMaxSize;
  }

  SNetPacket* const packet = NewPacket();
  // Raw datagram blob copy into the packet header.
  memcpy(&packet->header, dat, size);
  packet->mSize = static_cast<int32_t>(size);
  const SReceivePacket r{packet, address, port};
  mOutboundPackets.push_back(r);

  SignalSocketEvent();
}

/**
 * Acquires a packet from connector pool or allocates a new packet.
 */
SNetPacket* CNetUDPConnector::NewPacket()
{
  if (mPacketList.empty()) {
    return new (std::nothrow) SNetPacket{};
  }

  --mPacketPoolSize;
  SNetPacket* packet = mPacketList.ListGetNext();
  packet->ListUnlink();
  return packet;
}

/**
 * Connector worker loop: receives inbound data, sends outbound data, handles
 * shutdown, and sleeps on socket event with computed timeout.
 */
void CNetUDPConnector::Entry()
{
  const fa::string name = scfa::STR_Printf("CNetUDPConnector via port %d", GetLocalPort());
  scfa::SetThreadName(0xFFFFFFFF, name.c_str());
  THREAD_SetAffinity(false);
  ::SetThreadPriority(::GetCurrentThread(), 2);
  fa::recursive_mutex::scoped_lock lock{lock_};
  while (true) {
    if (!net_LogPackets && mPacketLogFile != nullptr) {
      ::fclose(mPacketLogFile);
      mPacketLogFile = nullptr;
    }
    ReceiveData();
    const LONGLONG timeout = SendData();
    if (mClosed && !mIsPulling) {
      // FA snapshots `next` before the delete, as ReceiveData's loop does: a
      // plain walk steps through the deleted node's links, which faulted
      // reading 0x20 when a client quit with several connections destroyed.
      for (auto* connection : mConnections.owners_safe()) {
        if (connection->IsDestroyedFlagSet()) {
          delete connection;
        }
      }
      if (mConnections.empty()) {
        break;
      }
    }
    lock.unlock();
    if (net_DebugCrash) {
      *static_cast<volatile int*>(nullptr) = 0;
    }

    LONGLONG startTime = 0;
    if (net_DebugLevel >= 3) {
      startTime = GetTime();
      const auto timeStr = scfa::FileTimeToString(startTime);
      scfa::Debugf("%s: pausing, timeout=%dms", timeStr.c_str(), timeout);
    }
    platform::net::WaitSocketEvent(event_, static_cast<std::uint32_t>(timeout));

    if (startTime != 0) {
      const auto time = GetTime();
      const auto timeStr = scfa::FileTimeToString(time);
      scfa::Debugf("%s: wait complete, elapsed=%dms", timeStr.c_str(), (time - startTime) / 1000);
    }
    lock.lock();
    platform::net::ResetSocketEvent(event_);
  }
}

/**
 * Flushes connector outbound packet queue, then computes next wake timeout
 * from per-connection send/backlog state.
 */
int32_t CNetUDPConnector::SendData()
{
  SCFA_PROFILE_ZONE_NAMED("CNetUDPConnector::SendData");
  int timeout = -1;
  int64_t curTime = GetTime();

  while (!mOutboundPackets.empty()) {
    const SReceivePacket packet = mOutboundPackets.front();
    mOutboundPackets.pop_front();

    sockaddr_in name;
    name.sin_family = AF_INET;
    name.sin_port = htons(packet.mPort);
    name.sin_addr.s_addr = htonl(packet.mAddr);

    const auto payload = packet.mPacket->GetPayload();
    const auto payloadSize = packet.mPacket->GetPayloadSize();

    // Added in our engine implementation (issue #232): an in-process transport
    // for this address.
    if (
      !NET_PeerTransportsActive() ||
      !NET_SendThroughPeerTransport(this, packet.mAddr, packet.mPort, payload, payloadSize)
    ) {
      platform::net::SendTo(socket_, static_cast<const char*>(payload), static_cast<int32_t>(payloadSize), name);
    }

    if (net_LogPackets) {
      LogPacket(0, curTime, packet.mAddr, packet.mPort, payload, packet.mPacket->mSize);
    }

    mSendStampBuffer.Add(0, curTime, packet.mPacket->mSize);
    if (net_DebugLevel >= 2) {
      fa::string packStr = packet.mPacket->ToString();
      fa::string hostStr = NET_GetHostName(packet.mAddr);
      curTime = GetTime();
      fa::string timeStr = scfa::FileTimeToString(curTime);
      scfa::Debugf("%s: send %s:%d, %s", timeStr.c_str(), hostStr.c_str(), packet.mPort, packStr.c_str());
    }
    DisposePacket(packet.mPacket);
  }

  for (auto* conn : mConnections.owners()) {
    int conTimeout = 0;
    while (true) {
      int backlogTimeout = 0;
      if (!conn->GetBacklogTimeout(curTime, backlogTimeout)) {
        conTimeout = backlogTimeout;
        break;
      }

      conTimeout = static_cast<int32_t>(conn->SendData());
      if (conTimeout != 0) {
        break;
      }
    }
    timeout = ChooseTimeout(timeout, conTimeout);
  }

  return timeout;
}

/**
 * Helper alias used by connection codepaths.
 *
 * Same as `DisposePacket`.
 */
void CNetUDPConnector::AddPacket(
  SNetPacket* packet
)
{
  DisposePacket(packet);
}
