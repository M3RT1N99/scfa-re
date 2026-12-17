// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
#include "Cluster.h"
#include "scfa/core/containers/ReadArchive.h"
#include "scfa/core/containers/WriteArchive.h"
#include "platform/Interlocked.h"
#include "legacy/math/X87Math.h"

#include <algorithm>
#include <bit>
#include <array>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <new>
#include <utility>
#include <vector>

#include <intrin.h>

#include "scfa/core/algorithms/AStarSearch.h"
#include "scfa/core/algorithms/MD5.h"
#include "scfa/core/containers/DList.h"
#include "scfa/core/containers/FastVector.h"
#include "legacy/algorithms/Sort.h"
#include "scfa/core/utils/SharedPtrUtils.h"
#include "scfa/core/utils/Global.h"
#include "legacy/containers/HashMap.h"
#include "legacy/containers/Vector.h"

namespace
{
  constexpr std::uint8_t kClusterSizeLog2ByLevel[] = {0u, 3u, 5u, 7u};
  constexpr std::uint8_t kClusterSizeByLevel[] = {1u, 8u, 32u, 128u};
  constexpr std::size_t kClusterSizeCount = sizeof(kClusterSizeByLevel) / sizeof(kClusterSizeByLevel[0]);

  constexpr std::uint32_t kOccupationKeySalt = 0x7BEF2693u;

  constexpr std::array<std::uint8_t, 4> kOccupationEdgeStartBit = {0u, 0u, 0u, 8u};
  constexpr std::array<std::uint8_t, 4> kOccupationEdgeStartLayer = {0u, 8u, 0u, 0u};
  constexpr std::array<std::uint8_t, 4> kOccupationEdgeBitStep = {1u, 1u, 0u, 0u};
  constexpr std::array<std::uint8_t, 4> kOccupationEdgeLayerStep = {0u, 0u, 1u, 1u};

  /**
   * One cell of the 9x9 octile search `BuildClusterEdgeCosts` runs from each
   * source node: a `scfa::DListItem` ring link (the search's FIFO open list)
   * followed by the cell's search state.
   */
  struct PathSearchFrontierNode : scfa::DListItem<PathSearchFrontierNode>
  {
    float pathCost = 0.0f;
    std::uint8_t visitFlags = 0;
    std::uint8_t packedCell = 0;
  };

  [[nodiscard]] std::int16_t PackedNodeKey(
    const scfa::HaStar::Cluster::Node& node
  ) noexcept
  {
    return static_cast<std::int16_t>(node.x | (static_cast<std::uint16_t>(node.z) << 8u));
  }

  void SortUniqueNodes(
    scfa::fastvector<scfa::HaStar::Cluster::Node>& nodes
  )
  {
    using Node = scfa::HaStar::Cluster::Node;
    fa::sort(nodes.begin(), nodes.end(), [](const Node& lhs, const Node& rhs) {
      return PackedNodeKey(lhs) < PackedNodeKey(rhs);
    });
    const auto uniqueEnd = std::unique(nodes.begin(), nodes.end(), [](const Node& lhs, const Node& rhs) {
      return PackedNodeKey(lhs) == PackedNodeKey(rhs);
    });
    nodes.erase(uniqueEnd, nodes.end());
  }

  /**
   * Finds the level-1 cluster's boundary nodes: walks the four edges of the 9x9 occupation window. Takes the inline
   * vector type: growing past its inline slots through the base `fastvector` would free the inline window.
   */
  void BuildOccupationEdgeContacts(
    const scfa::HaStar::OccupationData& occupationData,
    scfa::fastvector_n<scfa::HaStar::Cluster::Node, 16>& outNodes
  )
  {
    for (std::uint32_t edgeIndex = 0; edgeIndex < 4u; ++edgeIndex) {
      std::uint8_t currentBit = kOccupationEdgeStartBit[edgeIndex];
      std::uint8_t currentLayer = kOccupationEdgeStartLayer[edgeIndex];
      std::uint8_t runStart = 0xFFu;
      std::uint8_t runEnd = 0xFFu;

      for (std::uint8_t step = 0u; step <= 8u; ++step) {
        const bool occupied = (occupationData.mRows[currentLayer] & (1u << currentBit)) != 0u;
        if (occupied) {
          runEnd = step;
          if (runStart == 0xFFu) {
            runStart = step;
          }
        }

        if (runStart != 0xFFu && (step == 8u || step != runEnd)) {
          std::uint8_t midpoint = 0u;
          if (runStart <= 4u && runEnd >= 4u) {
            midpoint = 4u;
          } else if (runStart == 0u) {
            midpoint = 0u;
          } else if (runEnd == 8u) {
            midpoint = 8u;
          } else {
            midpoint = static_cast<std::uint8_t>(
              (static_cast<std::uint32_t>(runStart) + static_cast<std::uint32_t>(runEnd) + (runEnd < 4u ? 1u : 0u)) >>
              1u
            );
          }

          scfa::HaStar::Cluster::Node node{};
          if (kOccupationEdgeBitStep[edgeIndex] != 0u) {
            node.x = midpoint;
            node.z = currentLayer;
          } else {
            node.x = currentBit;
            node.z = midpoint;
          }
          outNodes.push_back(node);

          runStart = 0xFFu;
          runEnd = 0xFFu;
        }

        currentBit = static_cast<std::uint8_t>(currentBit + kOccupationEdgeBitStep[edgeIndex]);
        currentLayer = static_cast<std::uint8_t>(currentLayer + kOccupationEdgeLayerStep[edgeIndex]);
      }
    }

    SortUniqueNodes(outNodes);
  }
} // namespace

namespace scfa::HaStar
{
  /**
   * Orders two occupation windows by their 0x12 bytes (an inlined `memcmp(lhs, rhs, sizeof(OccupationData)) < 0`). The
   * occupation cache's `hash_compare` uses it to keep each bucket window sorted.
   */
  [[nodiscard]] bool operator<(
    const OccupationData& lhs,
    const OccupationData& rhs
  )
  {
    return std::memcmp(&lhs, &rhs, sizeof(OccupationData)) < 0;
  }

  /**
   * enclosing bucket fold is `fa::hash_map::_Buckno` MSVC8's `stdext::hash_value` for an occupation window:
   * `scfa::HashBytes` over its 0x12 bytes with salt 0x7BEF2693.
   */
  [[nodiscard]] std::size_t hash_value(
    const OccupationData& key
  )
  {
    const std::uint32_t keyHash = scfa::HashBytes(&key, sizeof(OccupationData), kOccupationKeySalt);
    return fa::hash_value(static_cast<long>(static_cast<std::int32_t>(keyHash)));
  }

  /**
   * Hashes a subcluster for the subcluster cache: a Murmur-style mix of `mLevel` seeded with 0x7BEF2693, then of
   * `hash_value` of each of the 16 cluster handles.
   */
  [[nodiscard]] std::size_t hash_value(
    const SubclusterData& key
  )
  {
    constexpr std::uint32_t kMul = 0x106D643Du;
    constexpr std::uint32_t kLevelXor = 0x7BEF2693u;

    std::uint32_t mixed = kMul * (static_cast<std::uint32_t>(key.mLevel) ^ kLevelXor);
    std::uint32_t hash = mixed ^ (mixed >> 13);
    for (const Cluster& cluster : key.mClusters) {
      mixed = kMul * (hash ^ hash_value(cluster));
      hash = mixed ^ (mixed >> 13);
    }
    return fa::hash_value(static_cast<long>(static_cast<std::int32_t>(hash)));
  }

  /**
   * Orders two subclusters by level first, then each of the 16 cluster handles by payload (`Cluster::cmp`). The
   * subcluster cache's `hash_compare` keeps each bucket window sorted by it.
   */
  [[nodiscard]] bool operator<(
    const SubclusterData& lhs,
    const SubclusterData& rhs
  )
  {
    if (lhs.mLevel != rhs.mLevel) {
      return lhs.mLevel < rhs.mLevel;
    }
    for (int i = 0; i < 16; ++i) {
      const int order = lhs.mClusters[i].cmp(rhs.mClusters[i]);
      if (order != 0) {
        return order < 0;
      }
    }
    return false;
  }
} // namespace scfa::HaStar

namespace
{

  /**
   * The occupation half of `ClusterCache`, built from the same MSVC8
   * `stdext::hash_map` template as the subcluster half below.
   *
   * and each list node is `{_Next, _Prev, pair<const key, Data*>}` - every key
   * access in those bodies is `node + 8`, and
   * `ClusterInternalCache<OccupationData>::Fetch` publishes `node + 8` as the
   * eviction key.
   */
  using OccupationCacheMap = fa::hash_map<scfa::HaStar::OccupationData, scfa::HaStar::Cluster::Data*>;

  /**
   * and the load-factor test is `mMaxidx <= size() / bucket_size` with the
   * MSVC8 `bucket_size = 4`. The nine bucket slots the occupation table re-arms
   * in `clear()` are the same `min_buckets + 1` this container seeds `mVec`
   * with.
   */
  using SubclusterCacheMap = fa::hash_map<scfa::HaStar::SubclusterData, scfa::HaStar::Cluster::Data*>;

  void RetainClusterData(
    scfa::HaStar::Cluster::Data* data
  )
  {
    if (data) {
      ++data->mRefs;
    }
  }

  void ReleaseClusterData(
    scfa::HaStar::Cluster::Data* data
  )
  {
    if (!data) {
      return;
    }

    --data->mRefs;
    if (data->mRefs != 0) {
      return;
    }

    if (data->mReleaseObject) {
      // `Cluster::Data::mReleaseObject`. `ICache::Evict` is that slot.
      data->mReleaseObject->Evict(data->mReleaseArg);
    }
    operator delete[](data);
  }

  void AssignClusterData(
    scfa::HaStar::Cluster& dst,
    const scfa::HaStar::Cluster& src
  )
  {
    if (dst.mData == src.mData) {
      return;
    }

    RetainClusterData(src.mData);
    ReleaseClusterData(dst.mData);
    dst.mData = src.mData;
  }

  void SetClusterData(
    scfa::HaStar::Cluster& dst,
    scfa::HaStar::Cluster::Data* data
  )
  {
    if (dst.mData == data) {
      return;
    }

    RetainClusterData(data);
    ReleaseClusterData(dst.mData);
    dst.mData = data;
  }

  /**
   * `scfa::HaStar::ClusterInternalCache<T>`: one `ICache` plus one
   * `fa::hash_map<T, Cluster::Data*>`, keyed directly on the build input
   * (`OccupationData` or `SubclusterData`). `ClusterCache::ClusterCache()`
   * constructs both instantiations in place, `mOccupationData`
   * and `mSubclusterData`.
   *
   * The constructor does not copy the cache-enabled flag into the map's traits slot: both construct sites pass the
   * same uninitialised stack byte and no member ever reads it back.
   *
   * Per instantiation:
   */
  template <class T>
  class ClusterInternalCache final : public scfa::HaStar::ICache
  {
  public:
    ClusterInternalCache() = default;

    /**
     * Severs every live entry's backpointer (asserting `data->mCache == this`, `ClusterCache.cpp:70`, then clearing
     * `mReleaseObject`/`mReleaseArg`) so a handle that outlives this cache never calls back into a destroyed.
     */
    ~ClusterInternalCache()
    {
      for (auto& entry : mVec) {
        scfa::HaStar::Cluster::Data* const data = entry.second;
        if (data->mReleaseObject != this) {
          scfa::HandleAssertFailure("invariant broken: data->mCache == this", 70, __FILE__);
        }
        data->mReleaseObject = nullptr;
        data->mReleaseArg = nullptr;
      }
    }

    /** Returns the cached cluster for `key`, building and caching one on a miss. */
    [[nodiscard]] scfa::HaStar::Cluster Fetch(
      const T& key
    )
    {
      scfa::HaStar::Cluster result{};

      const auto found = mVec.find(key);
      if (found != mVec.end()) {
        SetClusterData(result, found->second);
        return result;
      }

      scfa::HaStar::Cluster built = scfa::HaStar::ClusterBuild(key);
      const auto inserted = mVec.insert(typename Map::value_type(key, built.mData));
      if (!inserted.second) {
        scfa::HandleAssertFailure("invariant broken: ins.second", 87, __FILE__);
      } else {
        RetainClusterData(inserted.first->second);
        inserted.first->second->mReleaseObject = this;
        inserted.first->second->mReleaseArg = &inserted.first->first;
      }

      SetClusterData(result, inserted.first->second);
      return result;
    }

  private:
    using Map = fa::hash_map<T, scfa::HaStar::Cluster::Data*>;

    /**
     * `key` is the map node's key that `Fetch` published as `mReleaseArg`.
     */
    void Evict(
      const void* const key
    ) override
    {
      mVec.erase(*static_cast<const T*>(key));
    }

    Map mVec;
  };
} // namespace

namespace scfa::HaStar
{
  /**
   * The real backing object behind `ClusterCache`'s shared handle (see that
   * class's Doxygen block in `Cluster.h` for the handle/impl split's evidence
   * trail). Constructs/destroys its two `ClusterInternalCache<T>` members in
   * declaration order - reverse order on the way out.
   *
   * `ClusterInternalCache<T>` lives in this TU's anonymous namespace;
   * unqualified lookup from here finds it.
   */
  class ClusterCacheImpl
  {
  public:
    /**
     * Constructs `mOccupationData` then `mSubclusterData` in place - allocating the block this lands in
     * is the caller's job (`boost::shared_ptr<ClusterCacheImpl>`'s own constructor).
     */
    ClusterCacheImpl() = default;

    /**
     * Destroys `mSubclusterData` then `mOccupationData`, reproduced here by
     * ordinary reverse-declaration-order member destruction.
     */
    ~ClusterCacheImpl() = default;

    [[nodiscard]] scfa::HaStar::Cluster FetchCluster(
      const scfa::HaStar::OccupationData& occupationData
    )
    {
      return mOccupationData.Fetch(occupationData);
    }

    [[nodiscard]] scfa::HaStar::Cluster FetchCluster(
      const scfa::HaStar::SubclusterData& subclusterData
    )
    {
      return mSubclusterData.Fetch(subclusterData);
    }

    // Layout-transparent: `ClusterCache::FetchCluster` (below) is
    // handle-forwarding only and never reaches in here, so there is no
    // encapsulation to buy by hiding these - keeping them public lets
    // the offset asserts below run as ordinary namespace-scope checks.
    ClusterInternalCache<scfa::HaStar::OccupationData> mOccupationData;
    ClusterInternalCache<scfa::HaStar::SubclusterData> mSubclusterData;
  };
} // namespace scfa::HaStar

namespace
{
  void DestroySubclusterStorage(
    scfa::HaStar::Subcluster& subcluster
  )
  {
    delete[] subcluster.mArray;
    subcluster.mArray = nullptr;
    subcluster.mWidth = 0;
    subcluster.mHeight = 0;
  }

  void CreateSubclusterStorage(
    scfa::HaStar::Subcluster& subcluster,
    const int width,
    const int height
  )
  {
    subcluster.mWidth = width;
    subcluster.mHeight = height;

    const int clusterCount = width * height;
    subcluster.mArray = clusterCount > 0 ? new scfa::HaStar::Cluster[clusterCount] : nullptr;
  }

  // ------------------------------------------------------------------
  // scfa::HaStar cluster edge-cost search (octile grid label-correcting) tables.
  // The step costs are the game's own table values, not sqrt(2). The node
  // distance it is quantised
  // against uses the sqrt(2)-1 factor, so a straight-plus-diagonal route comes
  // out just under its octile distance and lands in bucket 0 rather than 1.
  constexpr std::array<float, 8> kOctileStepCost = {1.0f, 1.0f, 1.0f, 1.0f, 1.414f, 1.414f, 1.414f, 1.414f};
  constexpr std::array<std::int8_t, 8> kOctileRowDelta = {-1, 0, 1, 0, -1, 1, 1, -1};
  constexpr std::array<std::int8_t, 8> kOctileColDelta = {0, -1, 0, 1, -1, -1, 1, 1};
  // Diagonal neighbours (k>=4) may only relax once both of their orthogonal
  // neighbours have already been settled this expansion; orthogonals (k<4)
  // have no prerequisite.
  constexpr std::array<std::uint8_t, 8> kNeighborPrereqMask = {0u, 0u, 0u, 0u, 3u, 6u, 12u, 9u};

  // 9x9 expansion grid: cell (row z, column x) lives at grid[9*z + x].
  constexpr std::int32_t kEdgeSearchGridSpan = 9;
  constexpr std::int32_t kEdgeSearchGridCells = kEdgeSearchGridSpan * kEdgeSearchGridSpan; // 81

  /**
   * Builds the cluster's triangular edge-cost matrix. For each ordered node pair (s < t) it runs a label-correcting
   * octile-grid search (FIFO ring open-list over a 9x9 cell grid, seeded from node s) and, once the grid is settled.
   */
  void BuildClusterEdgeCosts(
    const scfa::HaStar::OccupationData& occupation,
    const scfa::fastvector<scfa::HaStar::Cluster::Node>& nodes,
    scfa::core::FastVectorInline<scfa::HaStar::Cluster::Edge>& outEdges
  )
  {
    using scfa::HaStar::Cluster;

    const std::uint32_t nodeCount = static_cast<std::uint32_t>(nodes.Size());

    if (nodeCount < 2u) {
      // No pairs: drop any heap storage and go back to the inline block.
      outEdges.ResetStorageToInline();
      return;
    }

    // Prefill the whole triangular matrix with -1 (unreachable).
    Cluster::Edge noEdge{};
    noEdge.cost = -1;
    outEdges.resize(Cluster::TriangularSize(nodeCount), noEdge);

    // 9x9 search grid.
    std::array<PathSearchFrontierNode, kEdgeSearchGridCells> grid{};
    const std::uint16_t* const layerRows = occupation.mRows;

    for (std::uint32_t source = 0u; source + 1u < nodeCount; ++source) {
      scfa::DListItem<PathSearchFrontierNode> openList;

      // Cell (row z, col x) encodes packedCell = (z << 4) | x.
      for (std::int32_t row = 0; row < kEdgeSearchGridSpan; ++row) {
        for (std::int32_t col = 0; col < kEdgeSearchGridSpan; ++col) {
          PathSearchFrontierNode& cell = grid[row * kEdgeSearchGridSpan + col];
          cell.pathCost = 0.0f;
          cell.visitFlags = 0u;
          cell.packedCell = static_cast<std::uint8_t>((row << 4) | col);
        }
      }

      // Seed the source node's cell into the open list.
      const Cluster::Node& sourceNode = nodes[source];
      PathSearchFrontierNode& seed = grid[sourceNode.z * kEdgeSearchGridSpan + sourceNode.x];
      seed.visitFlags = 1u;
      seed.ListLinkBefore(&openList);

      // Label-correcting drain of the FIFO ring.
      while (!openList.ListIsUnlinked()) {
        PathSearchFrontierNode* const current = openList.mNext->Get();
        current->ListUnlink();

        std::uint8_t settledMask = 0u;
        const std::int32_t currentRow = current->packedCell >> 4;
        const std::int32_t currentCol = current->packedCell & 0x0F;

        for (std::int32_t k = 0; k < 8; ++k) {
          if ((settledMask & kNeighborPrereqMask[k]) != kNeighborPrereqMask[k]) {
            continue;
          }

          const std::int32_t neighborRow = currentRow + kOctileRowDelta[k];
          const std::int32_t neighborCol = currentCol + kOctileColDelta[k];
          if (neighborCol < 0 || neighborRow < 0 || neighborCol > 8 || neighborRow > 8) {
            continue;
          }
          if ((static_cast<unsigned int>(layerRows[neighborRow]) & (1u << neighborCol)) == 0u) {
            continue;
          }

          const float candidateCost = kOctileStepCost[k] + current->pathCost;
          settledMask |= static_cast<std::uint8_t>(1u << k);

          PathSearchFrontierNode& neighbor = grid[neighborRow * kEdgeSearchGridSpan + neighborCol];
          if (neighbor.visitFlags != 0u && candidateCost >= neighbor.pathCost) {
            continue;
          }

          neighbor.visitFlags = 1u;
          neighbor.pathCost = candidateCost;
          neighbor.ListLinkBefore(&openList);
        }
      }

      // Emit the quantized edge cost for every later node t (source < t).
      for (std::uint32_t target = source + 1u; target < nodeCount; ++target) {
        const Cluster::Node& targetNode = nodes[target];
        const PathSearchFrontierNode& targetCell = grid[targetNode.z * kEdgeSearchGridSpan + targetNode.x];
        Cluster::Edge& edge = outEdges[Cluster::EdgeIndex(source, target)];
        edge.cost = targetCell.visitFlags == 0u ? std::int8_t{-1}
                                                : Cluster::Node::CostTo(sourceNode, targetNode, targetCell.pathCost);
      }
    }
  }
} // namespace

namespace scfa::HaStar
{
  /**
   * Drops every cluster node that has no non-negative edge to any other node, compacting both the node array and the
   * triangular edge matrix in place so that only reachable nodes and their pairwise edges survive.
   */
  void EraseUnconnectedNodes(
    scfa::fastvector<Cluster::Node>& ioNodes,
    scfa::fastvector<Cluster::Edge>& ioEdges
  )
  {
    // One byte per node.
    scfa::fastvector_n<char, 12> reachable;

    const std::uint32_t nodeCount = static_cast<std::uint32_t>(ioNodes.Size());
    reachable.resize(nodeCount, char{0});

    // Mark endpoints of every non-negative edge as reached.
    std::int32_t reachedCount = 0;
    for (std::uint32_t high = 1u; high < nodeCount; ++high) {
      std::uint32_t edgeIndex = Cluster::TriangularSize(high);
      for (std::uint32_t low = 0u; low < high; ++low, ++edgeIndex) {
        if (ioEdges[edgeIndex].cost >= 0) {
          reachedCount += (reachable[low] == 0) ? 1 : 0;
          reachedCount += (reachable[high] == 0) ? 1 : 0;
          reachable[low] = 1;
          reachable[high] = 1;
        }
      }
    }

    if (reachedCount == static_cast<std::int32_t>(nodeCount)) {
      return;
    }

    // Compact both arrays row by row, keeping only reached nodes and the
    // edges between them.
    std::size_t edgeWrite = 0u;
    std::size_t nodeWrite = 0u;
    for (std::uint32_t high = 0u; high < nodeCount; ++high) {
      if (reachable[high] == 0) {
        continue;
      }
      const std::uint32_t rowBase = Cluster::TriangularSize(high);
      for (std::uint32_t low = 0u; low < high; ++low) {
        if (reachable[low] != 0) {
          ioEdges[edgeWrite++] = ioEdges[rowBase + low];
        }
      }
      ioNodes[nodeWrite++] = ioNodes[high];
    }

    ioNodes.erase(ioNodes.begin() + nodeWrite, ioNodes.end());
    ioEdges.erase(ioEdges.begin() + edgeWrite, ioEdges.end());

    if (reachedCount != static_cast<std::int32_t>(ioNodes.Size())) {
      scfa::HandleAssertFailure("invariant broken: nnodes_used == ioNodes.size()", 168, __FILE__);
    }
    if (ioEdges.Size() != Cluster::TriangularSize(static_cast<std::uint32_t>(reachedCount))) {
      scfa::HandleAssertFailure("invariant broken: ioEdges.size() == TriangularSize(nnodes_used)", 169, __FILE__);
    }
  }

  /**
   * Initializes one `ICache` interface object by binding its vtable.
   */
  ICache::ICache() = default;

  Cluster::Cluster(
    const Cluster& other
  )
    : mData(other.mData)
  {
    RetainClusterData(mData);
  }

  Cluster& Cluster::operator=(
    const Cluster& other
  )
  {
    AssignClusterData(*this, other);
    return *this;
  }

  Cluster::~Cluster()
  {
    ReleaseClusterData(mData);
  }

  /**
   * Shared zero-node sentinel payload used by `ClusterBuild`. Initialized with
   * `mRefs=1` so the sentinel is never destroyed, no dispose callback, and zero
   * nodes; the trailing `mNodes[1]` flexible slot is value-initialized.
   */
  Cluster::Data Cluster::sDefaultConstructData = {1, nullptr, 0u, 0u, {{0u, 0u}}};

  /**
   * Quantizes one edge-cost ratio into a 0..31 cost bucket.
   */
  float Cluster::QuantizeEdgeCost(
    const float a,
    const float b
  )
  {
    // The logarithm is never rounded to float on its own.
    const float scaled = fa::ScaledLnQuotient(a, b, 6.0f);
    // Ceil as `frndint`, +1 when the value is above its nearest integer
    // (`cmova`, false when unordered), added to the `fistp`. An infinite or NaN
    // quotient stores the integer indefinite, which the clamp below turns into
    // bucket 0; a plain cast of `ceil(+inf)` is undefined, and clang's x64 code
    // saturated it into bucket 31 (difffuzz, plan WPR.21).
    const float nearest = std::nearbyint(scaled);
    int quantized =
      static_cast<int>(static_cast<std::uint32_t>(fa::RoundToInt(nearest)) + (scaled > nearest ? 1u : 0u));
    if (quantized > 31) {
      quantized = 31;
    }
    if (quantized < 0) {
      quantized = 0;
    }
    return static_cast<float>(quantized);
  }

  /**
   * Quantises `cost` against the octile distance between the two nodes.
   */
  std::int8_t Cluster::Node::CostTo(
    const Node& from,
    const Node& to,
    const float cost
  )
  {
    const float dx = std::fabs(static_cast<float>(static_cast<int>(from.x) - static_cast<int>(to.x)));
    const float dz = std::fabs(static_cast<float>(static_cast<int>(from.z) - static_cast<int>(to.z)));
    const float distance = (dz <= dx) ? (dz * 0.41421354f + dx) : (dx * 0.41421354f + dz);
    return static_cast<std::int8_t>(static_cast<int>(QuantizeEdgeCost(cost, distance)));
  }

  /** If the current payload is null, has a different node count, or is shared (refcount != 1). */
  void Cluster::SetData(
    const Cluster::Node* const nodes,
    const Cluster::Edge* const edges,
    const unsigned int nodeCount
  )
  {
    if (nodeCount >= 0x100u) {
      scfa::HandleAssertFailure("invariant broken: nnodes < 256", 58, __FILE__);
    }

    constexpr std::size_t kHeaderBytes = offsetof(Data, mNodes);
    const std::size_t nodeBytes = static_cast<std::size_t>(nodeCount) * sizeof(Node);
    const std::size_t edgeBytes = TriangularSize(nodeCount) * sizeof(Edge);

    Cluster::Data* payload = mData;
    const bool reuseInPlace =
      (payload != nullptr) && (static_cast<unsigned int>(payload->mNodeCount) == nodeCount) && (payload->mRefs == 1);

    if (!reuseInPlace) {
      const std::size_t totalBytes = kHeaderBytes + nodeBytes + edgeBytes;
      auto* const replacement = static_cast<Cluster::Data*>(::operator new[](totalBytes));
      replacement->mRefs = 1;
      replacement->mReleaseObject = nullptr;
      replacement->mReleaseArg = nullptr;
      replacement->mNodeCount = static_cast<std::uint8_t>(nodeCount);

      if (mData != nullptr) {
        --mData->mRefs;
        Cluster::Data* const prior = mData;
        if (prior->mRefs == 0) {
          if (prior->mReleaseObject != nullptr) {
            // Slot-0 virtual dispatch through `mReleaseObject`.
            prior->mReleaseObject->Evict(prior->mReleaseArg);
          }
          ::operator delete[](prior);
        }
      }

      mData = replacement;
      payload = replacement;
    }

    if (nodes != nullptr) {
      std::copy_n(nodes, nodeCount, payload->mNodes);
    }
    if (edges != nullptr) {
      std::copy_n(edges, TriangularSize(nodeCount), payload->Edges());
    }
  }

  /** Total-orders two cluster handles by their shared payload. Handles that reference the same Data compare equal. */
  int Cluster::cmp(
    const Cluster& other
  ) const
  {
    const Data* const self = mData;
    const Data* const rhs = other.mData;
    if (self == rhs) {
      return 0;
    }

    const unsigned int nodeCount = self->mNodeCount;

    // Counts that differ decide the order here.
    if (nodeCount != rhs->mNodeCount) {
      return (nodeCount < rhs->mNodeCount) ? -1 : 1;
    }

    const std::size_t payloadBytes = 1u + nodeCount * sizeof(Cluster::Node) + Cluster::TriangularSize(nodeCount);
    const int diff = std::memcmp(&self->mNodeCount, &rhs->mNodeCount, payloadBytes);
    return (diff < 0) ? -1 : (diff > 0 ? 1 : 0);
  }

  /**
   * Hashes one cluster handle's inline payload blob - the same `mNodeCount + Node[n] + Edge[n*(n-1)/2]` span
   * `Cluster::cmp` compares byte-for-byte - through the engine's general-purpose `scfa::HashBytes`.
   */
  unsigned int hash_value(
    const Cluster& cluster
  )
  {
    const Cluster::Data* const data = cluster.mData;
    const unsigned int nodeCount = data->mNodeCount;
    const std::size_t payloadBytes = 1u + nodeCount * sizeof(Cluster::Node) + Cluster::TriangularSize(nodeCount);
    return scfa::HashBytes(&data->mNodeCount, payloadBytes, 2079270547u);
  }

  /**
   * Builds a cluster payload from occupancy cell data. Extracts the boundary node set (`BuildOccupationEdgeContacts`),
   * computes the pairwise octile-search edge-cost matrix (`BuildClusterEdgeCosts`).
   */
  Cluster ClusterBuild(
    const OccupationData& occupationData
  )
  {
    scfa::fastvector_n<Cluster::Node, 16> nodes;
    scfa::fastvector_n<Cluster::Edge, 120> edges;

    BuildOccupationEdgeContacts(occupationData, nodes);
    BuildClusterEdgeCosts(occupationData, nodes, edges);
    EraseUnconnectedNodes(nodes, edges);

    Cluster cluster{};
    cluster.mData = &Cluster::sDefaultConstructData;
    ++Cluster::sDefaultConstructData.mRefs;
    cluster.SetData(nodes.begin(), edges.begin(), static_cast<unsigned int>(nodes.Size()));

    return cluster;
  }

  namespace
  {
    /**
     * One search cell of the subcluster merge: the running distance the search
     * reached this node with, plus the node's coordinates inside the parent
     * (level+1) cluster.
     */
    struct SubclusterCell
    {
      float mDistance;
      Cluster::Node mNode;
      std::uint8_t mPad[2];
    };

    [[nodiscard]] std::uint16_t PackedSubclusterNodeKey(
      const Cluster::Node& node
    ) noexcept
    {
      return static_cast<std::uint16_t>(node.x | (static_cast<std::uint16_t>(node.z) << 8u));
    }

    [[nodiscard]] std::size_t hash_value(
      const SubclusterCell& cell
    )
    {
      return fa::hash_value(static_cast<long>(PackedSubclusterNodeKey(cell.mNode)));
    }

    struct SubclusterCellLess
    {
      [[nodiscard]] static bool operator()(
        const SubclusterCell& lhs,
        const SubclusterCell& rhs
      ) noexcept
      {
        return PackedSubclusterNodeKey(lhs.mNode) < PackedSubclusterNodeKey(rhs.mNode);
      }
    };

    using SubclusterCellTraits = fa::hash_compare<SubclusterCell, SubclusterCellLess>;

    /**
     * One neighbour emitted by `SubclusterSearch::ExpandNode`: the distance
     * reached through this edge, the neighbour node, and the edge cost itself.
     */
    struct SubclusterNeighbour
    {
      float mDistance;
      Cluster::Node mNode;
      std::uint8_t mPad[2];
      float mEdgeCost;
    };

    /**
     * The Dijkstra the subcluster merge runs from each boundary node over the
     * 4x4 child clusters' edge graphs.
     *
     *   open-heap clear.
     *   instantiation (`ClusterBuild` seeds it with cost 0).
     *   `fa::hash_map<SubclusterCell, AStarNode>::find` / `clear`.
     */
    class SubclusterSearch final : public scfa::AStarSearch<SubclusterCell, SubclusterSearch, SubclusterCellTraits>
    {
    public:
      // The merge is a plain shortest-path relaxation: no heuristic, no
      // closest-cell tracking.
      [[nodiscard]] float GetHeuristicCost(
        const SubclusterCell&
      ) const noexcept
      {
        return 0.0f;
      }
      void NoteCandidateCell(
        const SubclusterCell&,
        float
      ) noexcept
      {}

      /**
       * Emits every neighbour reachable from `node` through the child clusters that contain it: for each child cluster
       * of the parent's 4x4 grid whose index rect covers the node.
       */
      bool ExpandNode(
        const SubclusterData& data,
        const node_type& node,
        std::vector<SubclusterNeighbour>& outNeighbours
      ) const;

      /**
       * Drains the open heap: expands the cheapest node, closes it, and relaxes every emitted neighbour -- fresh nodes
       * open with the reached cost, open nodes improve when the reached cost is lower.
       */
      bool Run(const SubclusterData& data);
    };

    bool SubclusterSearch::ExpandNode(
      const SubclusterData& data,
      const node_type& node,
      std::vector<SubclusterNeighbour>& outNeighbours
    ) const
    {
      const int level = data.mLevel;
      const int shift = sClusterSizeLog2[level];
      const int nodeX = node.mCell.mNode.x;
      const int nodeZ = node.mCell.mNode.z;

      const scfa::Rect2i childRect = ClusterIndexRect(nodeX, nodeZ, static_cast<std::uint8_t>(level), 4, 4);

      for (int childZ = childRect.z0; childZ != childRect.z1; ++childZ) {
        const int originZ = childZ << shift;
        for (int childX = childRect.x0; childX != childRect.x1; ++childX) {
          const int originX = childX << shift;

          const Cluster::Data* const child = data.mClusters[childX + 4 * childZ].mData;
          const std::uint32_t nodeCount = (child != nullptr) ? child->mNodeCount : 0u;
          if (nodeCount == 0u) {
            continue;
          }

          const Cluster::Node* const nodes = child->mNodes;
          const Cluster::Edge* const edges = child->Edges();

          std::uint32_t fromIndex = 0u;
          for (; fromIndex < nodeCount; ++fromIndex) {
            if (
              nodes[fromIndex].x == static_cast<std::uint8_t>(nodeX - originX) &&
              nodes[fromIndex].z == static_cast<std::uint8_t>(nodeZ - originZ)
            ) {
              break;
            }
          }
          if (fromIndex == nodeCount) {
            continue;
          }

          for (std::uint32_t toIndex = 0u; toIndex < nodeCount; ++toIndex) {
            if (toIndex == fromIndex) {
              continue;
            }

            const std::int8_t bucket = edges[Cluster::EdgeIndex(fromIndex, toIndex)].cost;
            if (bucket < 0) {
              continue;
            }

            const float edgeCost =
              Cluster::DequantizeEdgeCost(bucket, Cluster::NodeOctileDistance(*child, fromIndex, toIndex));

            SubclusterNeighbour neighbour{};
            neighbour.mDistance = node.mCell.mDistance + edgeCost;
            neighbour.mNode.x = static_cast<std::uint8_t>(originX + nodes[toIndex].x);
            neighbour.mNode.z = static_cast<std::uint8_t>(originZ + nodes[toIndex].z);
            neighbour.mEdgeCost = edgeCost;
            outNeighbours.push_back(neighbour);
          }
        }
      }

      return false;
    }

    bool SubclusterSearch::Run(
      const SubclusterData& data
    )
    {
      std::vector<SubclusterNeighbour> neighbours;

      while (!OpenSet().empty()) {
        node_type* const current = OpenSet().top();

        neighbours.clear();
        if (ExpandNode(data, *current, neighbours)) {
          return true;
        }

        current->mState = scfa::AStarNodeState::Closed;
        (void)OpenSet().Pop();

        for (const SubclusterNeighbour& neighbour : neighbours) {
          SubclusterCell cell{};
          cell.mDistance = neighbour.mDistance;
          cell.mNode = neighbour.mNode;

          node_type& next = FindOrCreateNode(cell);
          const float reachedCost = current->mCost + neighbour.mEdgeCost;

          switch (next.mState) {
          case scfa::AStarNodeState::Unvisited: {
            next.mState = scfa::AStarNodeState::Open;
            next.mEstimate = 0.0f;
            next.mParent = current;
            next.mCell = cell;
            next.mCost = reachedCost;
            next.mHandle = OpenSet().Push(reachedCost, &next);
            break;
          }

          case scfa::AStarNodeState::Open: {
            if (next.mCost > reachedCost) {
              next.mParent = current;
              next.mCell = cell;
              next.mCost = reachedCost;
              OpenSet().UpdatePriority(next.mHandle, next.mEstimate + reachedCost);
            }
            break;
          }

          case scfa::AStarNodeState::Closed:
          default:
            // "neib->mState == CLOSED", AStarSearch.h:253
            assert(next.mState == scfa::AStarNodeState::Closed);
            break;
          }
        }
      }

      return false;
    }

    /**
     * Gathers the parent cluster's boundary node set from its sixteen children: every child node that lands on the
     * parent-size grid boundary (`x` or `z` a multiple of the level+1 cluster size) is appended in parent-local.
     */
    void CollectSubclusterBoundaryNodes(
      const SubclusterData& data,
      scfa::fastvector_n<Cluster::Node, 64>& outNodes
    )
    {
      const int level = data.mLevel;
      const int boundaryMask = sClusterSize[level + 1] - 1;
      const int shift = sClusterSizeLog2[level];

      outNodes.clear();
      for (int childZ = 0; childZ < 4; ++childZ) {
        for (int childX = 0; childX < 4; ++childX) {
          const Cluster::Data* const child = data.mClusters[childX + 4 * childZ].mData;
          const std::uint32_t nodeCount = (child != nullptr) ? child->mNodeCount : 0u;
          for (std::uint32_t index = 0u; index < nodeCount; ++index) {
            const int parentX = (childX << shift) + child->mNodes[index].x;
            const int parentZ = (childZ << shift) + child->mNodes[index].z;
            if ((parentX & boundaryMask) != 0 && (parentZ & boundaryMask) != 0) {
              continue;
            }
            Cluster::Node node{};
            node.x = static_cast<std::uint8_t>(parentX);
            node.z = static_cast<std::uint8_t>(parentZ);
            outNodes.push_back(node);
          }
        }
      }

      SortUniqueNodes(outNodes);
    }
  } // namespace

  /**
   * Builds one level-N cluster from its sixteen level-(N-1) children: collects the parent-boundary node set
   * (`CollectSubclusterBoundaryNodes`), sizes the triangular edge table to n(n-1)/2 "no edge" buckets.
   */
  Cluster ClusterBuild(
    const SubclusterData& subclusterData
  )
  {
    scfa::fastvector_n<Cluster::Node, 64> nodes;
    scfa::fastvector_n<Cluster::Edge, 50> edges;

    CollectSubclusterBoundaryNodes(subclusterData, nodes);

    const std::uint32_t nodeCount = static_cast<std::uint32_t>(nodes.Size());
    Cluster::Edge noEdge{};
    noEdge.cost = -1;
    edges.resize(Cluster::TriangularSize(nodeCount), noEdge);

    SubclusterSearch search;
    for (std::uint32_t high = 1u; high < nodeCount; ++high) {
      search.ResetSearch();

      SubclusterCell start{};
      start.mNode = nodes[high];
      start.mDistance = 0.0f;
      search.AddStartNode(start, search);
      (void)search.Run(subclusterData);

      for (std::uint32_t low = 0u; low < high; ++low) {
        SubclusterCell key{};
        key.mNode = nodes[low];
        const auto* const found = search.Nodes().Find(key);
        if (found == nullptr) {
          continue;
        }
        edges[Cluster::EdgeIndex(low, high)].cost =
          Cluster::Node::CostTo(nodes[low], nodes[high], found->mCell.mDistance);
      }
    }

    EraseUnconnectedNodes(nodes, edges);

    Cluster cluster{};
    cluster.mData = &Cluster::sDefaultConstructData;
    ++Cluster::sDefaultConstructData.mRefs;
    cluster.SetData(nodes.begin(), edges.begin(), static_cast<unsigned int>(nodes.Size()));
    return cluster;
  }

  /**
   * Note: `ClusterCache` is the two-word `boost::shared_ptr<ClusterCacheImpl>` handle.
   */
  ClusterCache::~ClusterCache() = default;

  /**
   * Doxygen block on the declaration (`Cluster.h`) for the full evidence
   * trail.
   */
  void InitializeClusterCache(
    ClusterCache& outCache
  )
  {
    // control block this `shared_ptr` makes; formerly hand-built in BoostWrappers over a raw vtable probe.
    outCache.mImpl.reset(new ClusterCacheImpl());
  }

  Subcluster::Subcluster()
    : mArray(nullptr)
    , mWidth(0)
    , mHeight(0)
  {}

  Subcluster::Subcluster(
    const int width,
    const int height
  )
    : mArray(nullptr)
    , mWidth(0)
    , mHeight(0)
  {
    CreateSubclusterStorage(*this, width, height);
  }

  Subcluster::~Subcluster()
  {
    DestroySubclusterStorage(*this);
  }

  // Added in our engine implementation (sim_PathReplay): the dirty stamps of the maps a recorded path
  // search read (Cluster.h).
  std::uint32_t gClusterDirtySerial = 0u;
  std::uint32_t gClusterMapEpoch = 0u;
  void (*gClusterMapGoneHook)() = nullptr;

  namespace
  {
    std::unordered_map<const ClusterMap*, ClusterDirtyStamps>& ClusterStampTable()
    {
      static std::unordered_map<const ClusterMap*, ClusterDirtyStamps> table;
      return table;
    }

    ClusterDirtyStamps* FindClusterDirtyStamps(
      const ClusterMap& map
    )
    {
      auto& table = ClusterStampTable();
      if (table.empty()) {
        return nullptr;
      }
      const auto found = table.find(&map);
      return found != table.end() ? &found->second : nullptr;
    }

    /// The map is made, freed or loaded: its clusters are new, and searches recorded before can't be taken.
    void ForgetClusterDirtyStamps(
      const ClusterMap& map
    )
    {
      ++gClusterMapEpoch;
      (void)ClusterStampTable().erase(&map);
    }

    void StampClusterRect(
      ClusterDirtyStamps& stamps,
      const Subcluster& level,
      const std::uint8_t levelIndex,
      const scfa::Rect2i& rect,
      const std::uint32_t serial
    )
    {
      std::vector<std::uint32_t>& row = stamps.mLevels[levelIndex];
      const int width = static_cast<int>(level.mWidth);
      const int height = static_cast<int>(level.mHeight);
      for (int z = std::max(rect.z0, 0); z < std::min(rect.z1, height); ++z) {
        for (int x = std::max(rect.x0, 0); x < std::min(rect.x1, width); ++x) {
          const std::size_t index = static_cast<std::size_t>(x) + static_cast<std::size_t>(z) * width;
          if (index < row.size()) {
            row[index] = serial;
          }
        }
      }
    }
  } // namespace

  const ClusterDirtyStamps& ClusterDirtyStampsFor(
    const ClusterMap& map
  )
  {
    const auto [it, made] = ClusterStampTable().try_emplace(&map);
    if (made) {
      for (std::uint32_t level = 1u; level <= map.mNumLevels && level < 4u; ++level) {
        const Subcluster& clusters = map.mLevels[level];
        it->second.mLevels[level].assign(
          static_cast<std::size_t>(clusters.mWidth) * static_cast<std::size_t>(clusters.mHeight), 0u
        );
      }
    }
    return it->second;
  }

  bool ClusterIsClean(
    const ClusterMap& map,
    const int level,
    const int x,
    const int z
  ) noexcept
  {
    // WorkOnCluster's own test: a set bit means the cluster needs a rebuild.
    const scfa::BitArray2D& checkLevel = map.mCheckLevels[level];
    const int bitMask = 1 << (z & 0x1F);
    const unsigned int rowWord = static_cast<unsigned int>(z) >> 5;
    const int bitIndex = x + static_cast<int>(rowWord * static_cast<unsigned int>(checkLevel.width));
    return (checkLevel.ptr[bitIndex] & bitMask) == 0;
  }

  ClusterMap::ClusterMap(
    IOccupationSource* const source,
    const unsigned int widthM,
    const unsigned int heightM,
    const ClusterCache& cache,
    const unsigned int numLevels,
    const scfa::Rect2i& area
  )
    : mNumLevels(numLevels)
    , mWidth(0)
    , mHeight(0)
    , mSrc(source)
    , mCache(cache)
    , mLevels{}
    , mCheckLevels{}
    , mIsDone(0u)
    , mProgress(0u)
    , mArea(area)
  {
    if (mNumLevels >= kClusterSizeCount) {
      scfa::HandleAssertFailure("invariant broken: numlevels <= MAX_LEVEL", 29, __FILE__);
      mNumLevels = static_cast<std::uint32_t>(kClusterSizeCount - 1);
    }

    const unsigned int levelSize = kClusterSizeByLevel[mNumLevels];
    const int alignMask = ~static_cast<int>(levelSize - 1u);
    mWidth = alignMask & static_cast<int>(levelSize + widthM - 1u);
    mHeight = alignMask & static_cast<int>(levelSize + heightM - 1u);

    for (std::uint32_t level = 1u; level <= mNumLevels; ++level) {
      const unsigned int clusterSize = kClusterSizeByLevel[level];
      const unsigned int levelWidth = static_cast<unsigned int>(mWidth) / clusterSize;
      const unsigned int levelHeight = static_cast<unsigned int>(mHeight) / clusterSize;

      Subcluster& levelStorage = mLevels[level];
      DestroySubclusterStorage(levelStorage);
      CreateSubclusterStorage(levelStorage, static_cast<int>(levelWidth), static_cast<int>(levelHeight));

      mCheckLevels[level].Reset(levelWidth, levelHeight);
      mCheckLevels[level].FillRect(0, 0, static_cast<int>(levelWidth), static_cast<int>(levelHeight), true);
    }
    ForgetClusterDirtyStamps(*this); // Added in our engine implementation (sim_PathReplay)
  }

  ClusterMap::~ClusterMap()
  {
    ForgetClusterDirtyStamps(*this); // Added in our engine implementation (sim_PathReplay)
    if (gClusterMapGoneHook != nullptr) {
      gClusterMapGoneHook(); // Added in our engine implementation (sim_PathReplay): kept cluster handles go before
                             // their cache
    }
  }

  Cluster ClusterCache::FetchCluster(
    const OccupationData& occupationData
  )
  {
    if (mImpl.get() == nullptr) {
      return Cluster{};
    }
    return mImpl->FetchCluster(occupationData);
  }

  Cluster ClusterCache::FetchCluster(
    const SubclusterData& subclusterData
  )
  {
    if (mImpl.get() == nullptr) {
      return Cluster{};
    }
    return mImpl->FetchCluster(subclusterData);
  }

  scfa::Rect2i ClusterMap::ClusterRect(
    const scfa::Rect2i& worldRect,
    const std::uint8_t level
  ) const
  {
    const int clusterSize = static_cast<int>(kClusterSizeByLevel[level]);
    const int alignMask = -clusterSize;

    scfa::Rect2i out{};
    out.z1 = (alignMask & (worldRect.z1 + clusterSize - 1)) + 1;
    if (out.z1 >= mHeight) {
      out.z1 = mHeight;
    }

    out.x1 = (alignMask & (worldRect.x1 + clusterSize - 1)) + 1;
    if (out.x1 >= mWidth) {
      out.x1 = mWidth;
    }

    out.z0 = alignMask & (worldRect.z0 - 1);
    if (out.z0 < 0) {
      out.z0 = 0;
    }

    out.x0 = alignMask & (worldRect.x0 - 1);
    if (out.x0 < 0) {
      out.x0 = 0;
    }

    return out;
  }

  scfa::Rect2i ClusterMap::ClusterIndexRect(
    const scfa::Rect2i& worldRect,
    const std::uint8_t level
  ) const
  {
    const std::uint8_t shift = kClusterSizeLog2ByLevel[level];

    scfa::Rect2i out{};
    out.z1 = ((worldRect.z1 - 1) >> shift) + 1;
    const int maxZ = (mHeight >> shift);
    if (out.z1 >= maxZ) {
      out.z1 = maxZ;
    }

    out.x1 = ((worldRect.x1 - 1) >> shift) + 1;
    const int maxX = (mWidth >> shift);
    if (out.x1 >= maxX) {
      out.x1 = maxX;
    }

    out.z0 = (worldRect.z0 - 1) >> shift;
    if (out.z0 < 0) {
      out.z0 = 0;
    }

    out.x0 = (worldRect.x0 - 1) >> shift;
    if (out.x0 < 0) {
      out.x0 = 0;
    }

    return out;
  }

  std::atomic<std::uint32_t> gClusterDirtyVersion{0u};
  void (*gClusterWriteHook)() = nullptr;
  thread_local bool tClusterAhead = false;
  thread_local bool tClusterAheadStopped = false;

  void ClusterMap::DirtyRect(
    const scfa::Rect2i& worldRect
  )
  {
    // Added in our engine implementation (sim_ParallelPath): searches running ahead finish first, and they learn
    // that clusters changed.
    if (gClusterWriteHook != nullptr) {
      gClusterWriteHook();
    }
    gClusterDirtyVersion.fetch_add(1u, std::memory_order_relaxed);

    // Added in our engine implementation (sim_PathReplay): the clusters marked below get this call's
    // serial in their stamps.
    const std::uint32_t dirtySerial = ++gClusterDirtySerial;
    ClusterDirtyStamps* const stamps = FindClusterDirtyStamps(*this);

    scfa::Rect2i expandedRect{};
    expandedRect.x0 = mArea.x0 + worldRect.x0;
    expandedRect.z0 = mArea.z0 + worldRect.z0;
    expandedRect.x1 = mArea.x1 + worldRect.x1;
    expandedRect.z1 = mArea.z1 + worldRect.z1;

    mIsDone = 0u;

    if (mNumLevels == 0u) {
      return;
    }

    scfa::BitArray2D* levelBits = &mCheckLevels[1];
    for (std::uint8_t level = 1; level <= static_cast<std::uint8_t>(mNumLevels); ++level, ++levelBits) {
      const scfa::Rect2i clusterRect = ClusterIndexRect(expandedRect, level);
      levelBits->FillRect(
        clusterRect.x0, clusterRect.z0, clusterRect.x1 - clusterRect.x0, clusterRect.z1 - clusterRect.z0, true
      );
      if (stamps != nullptr) {
        StampClusterRect(*stamps, mLevels[level], level, clusterRect, dirtySerial);
      }
    }
  }

  bool ClusterMap::WorkOnCluster(
    const int width,
    const int height,
    const int level,
    int& budget
  )
  {
    scfa::BitArray2D& checkLevel = mCheckLevels[level];
    const int bitMask = 1 << (height & 0x1F);
    const unsigned int rowWord = static_cast<unsigned int>(height) >> 5;
    const int bitIndex = width + static_cast<int>(rowWord * static_cast<unsigned int>(checkLevel.width));

    if ((checkLevel.ptr[bitIndex] & bitMask) == 0) {
      return true;
    }

    // Added in our engine implementation (sim_ParallelPath): a search running ahead stops at a dirty cluster; the
    // search on its turn rebuilds it.
    if (tClusterAhead) {
      tClusterAheadStopped = true;
      return false;
    }

    if (budget <= 0) {
      return false;
    }

    if (gClusterWriteHook != nullptr) {
      gClusterWriteHook(); // Added in our engine implementation (sim_ParallelPath): searches running ahead finish
                           // before the rebuild
    }

    Cluster resolvedCluster{};

    if (level == 1) {
      OccupationData occupationData{};
      mSrc->GetOccupationData(8 * width, 8 * height, occupationData);
      resolvedCluster = mCache.FetchCluster(occupationData);
      budget -= 10;
    } else {
      SubclusterData subclusterData{};
      subclusterData.mLevel = level - 1;

      const Subcluster& childLevel = mLevels[level - 1];
      int writeIndex = 0;
      for (int childY = 4 * height; childY < 4 * height + 4; ++childY) {
        for (int childX = 4 * width; childX < 4 * width + 4; ++childX) {
          if (!WorkOnCluster(childX, childY, level - 1, budget)) {
            return false;
          }

          const int childIndex = childX + childY * childLevel.mWidth;
          AssignClusterData(subclusterData.mClusters[writeIndex], childLevel.mArray[childIndex]);
          ++writeIndex;
        }
      }

      resolvedCluster = mCache.FetchCluster(subclusterData);
      budget -= 10;
    }

    Subcluster& outLevel = mLevels[level];
    const int outIndex = width + height * outLevel.mWidth;
    AssignClusterData(outLevel.mArray[outIndex], resolvedCluster);

    (void)checkLevel.ClearBitAndReturnWord(width, static_cast<unsigned int>(height));
    return true;
  }

  void ClusterMap::SaveExact(
    scfa::WriteArchive* const archive
  ) const
  {
    archive->WriteBool(mIsDone != 0u);
    archive->WriteUInt(mProgress);

    for (std::uint32_t level = 1u; level <= mNumLevels; ++level) {
      const scfa::BitArray2D& bits = mCheckLevels[level];
      archive->WriteBytes(bits.ptr, static_cast<std::size_t>(bits.size) * sizeof(std::int32_t));

      const Subcluster& clusters = mLevels[level];
      const int count = clusters.mWidth * clusters.mHeight;
      for (int index = 0; index < count; ++index) {
        const Cluster::Data* const data = clusters.mArray[index].mData;
        if (data == nullptr) {
          archive->WriteUShort(0xFFFFu);
          continue;
        }

        const std::size_t nodes = data->mNodeCount;
        archive->WriteUShort(static_cast<unsigned short>(nodes));
        const std::size_t bytes =
          nodes * sizeof(Cluster::Node) + Cluster::TriangularSize(static_cast<std::uint32_t>(nodes));
        if (bytes != 0u) {
          archive->WriteBytes(&data->mNodes[0], bytes);
        }
      }
    }
  }

  void ClusterMap::LoadExact(
    scfa::ReadArchive* const archive,
    std::unordered_map<std::string, Cluster>& shared
  )
  {
    ForgetClusterDirtyStamps(*this); // Added in our engine implementation (sim_PathReplay): every cluster is replaced
    bool isDone = false;
    archive->ReadBool(&isDone);
    mIsDone = isDone ? 1u : 0u;
    archive->ReadUInt(&mProgress);

    std::string payload;
    for (std::uint32_t level = 1u; level <= mNumLevels; ++level) {
      scfa::BitArray2D& bits = mCheckLevels[level];
      archive->ReadBytes(bits.ptr, static_cast<std::size_t>(bits.size) * sizeof(std::int32_t));

      Subcluster& clusters = mLevels[level];
      const int count = clusters.mWidth * clusters.mHeight;
      for (int index = 0; index < count; ++index) {
        unsigned short nodes = 0u;
        archive->ReadUShort(&nodes);
        if (nodes == 0xFFFFu) {
          clusters.mArray[index] = Cluster{};
          continue;
        }

        const std::size_t nodeBytes = static_cast<std::size_t>(nodes) * sizeof(Cluster::Node);
        const std::size_t bytes = nodeBytes + Cluster::TriangularSize(nodes);
        payload.assign(bytes + 1u, '\0');
        payload[0] = static_cast<char>(nodes);
        if (bytes != 0u) {
          archive->ReadBytes(payload.data() + 1, bytes);
        }

        auto found = shared.find(payload);
        if (found == shared.end()) {
          std::vector<Cluster::Node> nodeList(nodes);
          std::vector<Cluster::Edge> edgeList((bytes - nodeBytes) / sizeof(Cluster::Edge));
          std::memcpy(nodeList.data(), payload.data() + 1, nodeBytes);
          std::memcpy(edgeList.data(), payload.data() + 1 + nodeBytes, bytes - nodeBytes);
          Cluster built{};
          built.SetData(nodeList.data(), edgeList.data(), nodes);
          found = shared.emplace(payload, built).first;
        }
        clusters.mArray[index] = found->second;
      }
    }
  }

  void ClusterMap::BackgroundWork(
    int& budget
  )
  {
    const bool unlimitedBudget = (budget == INT_MAX);

    while (mIsDone == 0u) {
      if (budget <= 0) {
        break;
      }

      unsigned int clusterX = 0u;
      unsigned int clusterY = 0u;
      if (mCheckLevels[mNumLevels].AnyBitSet(&clusterX, &clusterY, &mProgress)) {
        if (unlimitedBudget) {
          budget = INT_MAX;
        }

        (void)WorkOnCluster(
          static_cast<int>(clusterX), static_cast<int>(clusterY), static_cast<int>(mNumLevels), budget
        );
      } else {
        mIsDone = 1u;
      }
    }
  }
} // namespace scfa::HaStar
