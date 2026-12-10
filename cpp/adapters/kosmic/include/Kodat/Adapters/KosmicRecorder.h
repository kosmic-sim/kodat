#pragma once

#include <Kodat/Hdf5/KodatFile.h>
#include <Kodat/Schema/FieldInfo.h>
#include <Kodat/Schema/MetadataTree.h>

#include <Kosmic/Configuration/FieldConfiguration.h>
#include <Kosmic/Stage/Recorder.h>

#include <cstdint>
#include <cstdio>
#include <string>

namespace kodat::adapters::kosmic_core {

/// Stage recorder implementing kosmic::core::stage::Recorder and CheckpointRecorder.
/// Persists snapshots at `snapshotEvery` steps and transactional checkpoints on demand.
class KodatRecorder {
public:
  KodatRecorder(hdf5::KodatFile& file, std::string stagePath, std::uint64_t snapshotEvery = 10)
      : file_(file), stagePath_(std::move(stagePath)), snapshotEvery_(snapshotEvery) {}

  template <typename Context, typename Config>
  void record(Context& /*ctx*/, const Config& config) {
    if (snapshotEvery_ > 0 && config.clock.step % snapshotEvery_ == 0) {
      writeSnapshot(config, formatStep(config.clock.step));
    }
  }

  template <typename Context, typename Config>
  void recordFinal(Context& /*ctx*/, const Config& config) {
    writeSnapshot(config, formatStep(config.clock.step));
    file_.flush();
  }

  template <typename Context, typename Config>
  void checkpoint(Context& /*ctx*/, const Config& config) {
    const std::string ckptId = "ckpt_" + formatStep(config.clock.step);
    const std::string staging = stagePath_ + "/checkpoints/.staging/" + ckptId;
    schema::MetadataTree meta;
    meta.set("kosmic.core/record_version", schema::kRecordVersion);
    meta.set("kosmic.core/clock/t", config.clock.t);
    meta.set("kosmic.core/clock/dt", config.clock.dt);
    meta.set("kosmic.core/clock/a", config.clock.a);
    meta.set("kosmic.core/clock/aDot", config.clock.aDot);
    meta.set("kosmic.core/clock/step", config.clock.step);
    file_.writeMetadata(staging + "/metadata", meta);
    file_.commitCheckpoint(stagePath_, ckptId);
  }

private:
  static std::string formatStep(std::uint64_t step) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "step_%06llu", static_cast<unsigned long long>(step));
    return std::string(buf);
  }

  template <typename Config>
  void writeSnapshot(const Config& config, const std::string& label) {
    const std::string base = stagePath_ + "/snapshots/" + label;
    schema::MetadataTree meta;
    meta.set("kosmic.core/clock/t", config.clock.t);
    meta.set("kosmic.core/clock/dt", config.clock.dt);
    meta.set("kosmic.core/clock/a", config.clock.a);
    meta.set("kosmic.core/clock/aDot", config.clock.aDot);
    meta.set("kosmic.core/clock/step", config.clock.step);
    file_.writeMetadata(base + "/metadata", meta);
  }

  hdf5::KodatFile& file_;
  std::string stagePath_;
  std::uint64_t snapshotEvery_ = 10;
};

}  // namespace kodat::adapters::kosmic_core
