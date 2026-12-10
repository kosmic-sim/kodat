#pragma once

#include <Kodat/Schema/MetadataTree.h>
#include <Kodat/Schema/TypeDescriptor.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace kodat::schema {

inline constexpr std::string_view kSchemaVersion = "1.0";
inline constexpr std::uint32_t kRecordVersion = 1u;

enum class Placement : std::uint8_t {
  SITE = 0,
  LINK = 1,
  CELL = 2,
  HOMOGENEOUS = 3,
};

/// Canonical descriptor of an exported field block.
struct FieldInfo {
  std::string sector;
  std::string field;
  Placement placement = Placement::SITE;
  TypeDescriptor type{};
  std::vector<std::size_t> globalExtents;
  std::vector<std::size_t> globalBegin;
  std::vector<std::size_t> extents;
  std::size_t valuesPerSite = 1;

  std::size_t valueCount() const noexcept {
    if (placement == Placement::HOMOGENEOUS) return 1;
    std::size_t n = valuesPerSite;
    for (std::size_t e : extents) n *= e;
    return n;
  }

  std::size_t byteCount() const noexcept { return valueCount() * type.byteSize(); }
};

/// Opaque named, versioned byte blob for stateful strategies (PersistentStrategy).
struct StrategyBlob {
  std::string name;
  std::uint32_t version = 1;
  std::vector<std::byte> bytes;
};

/// Lineage record for simulations branched from an earlier checkpoint.
struct LineageInfo {
  std::string parentExperiment;
  std::string parentSimulation;
  std::string parentCheckpoint;
  std::uint64_t branchStep = 0;
};

/// Complete metadata + strategy-state payload of a checkpoint.
struct CheckpointRecord {
  MetadataTree metadata;
  std::vector<StrategyBlob> strategyStates;
};

}  // namespace kodat::schema
