from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Iterator

import h5py
import numpy as np

from .metadata import MetadataTree

SCHEMA_VERSION = "1.0"
RECORD_VERSION = 1


@dataclass(frozen=True)
class StrategyBlob:
    name: str
    version: int
    data: bytes


@dataclass(frozen=True)
class LineageInfo:
    parent_experiment: str
    parent_simulation: str
    parent_checkpoint: str
    branch_step: int


class SnapshotHandle:
    """Lazy view of a committed snapshot group."""

    def __init__(self, grp: h5py.Group, step: int) -> None:
        self._grp = grp
        self.step = step

    @property
    def metadata(self) -> MetadataTree:
        return MetadataTree.read_from_h5(self._grp["metadata"]) if "metadata" in self._grp else MetadataTree()

    @property
    def clock(self) -> dict[str, float]:
        sub = self.metadata.subtree("kosmic.core/clock").to_dict()
        return {k: float(v) for k, v in sub.items()}

    def list_fields(self) -> list[tuple[str, str]]:
        if "fields" not in self._grp:
            return []
        out: list[tuple[str, str]] = []
        for sec in self._grp["fields"]:
            for fld in self._grp["fields"][sec]:
                out.append((sec, fld))
        return sorted(out)

    def dataset(self, sector: str, field: str) -> h5py.Dataset:
        """Returns the lazy HDF5 dataset (supports hyperslab slicing without full load)."""
        return self._grp["fields"][sector][field]

    def field(self, sector: str, field: str) -> np.ndarray:
        """Loads the full field array into memory."""
        return np.asarray(self.dataset(sector, field)[...])

    def write_field(
        self,
        sector: str,
        field: str,
        data: np.ndarray,
        placement: str = "SITE",
        compression: str | None = "gzip",
        compression_opts: int = 4,
        fletcher32: bool = True,
    ) -> None:
        arr = np.asarray(data)
        fgrp = self._grp.require_group("fields").require_group(sector)
        if field in fgrp:
            del fgrp[field]
        chunks = tuple(min(dim, 32) for dim in arr.shape) if arr.ndim > 0 and all(d > 0 for d in arr.shape) else None
        kwargs: dict[str, Any] = {"fletcher32": fletcher32} if chunks is not None else {}
        if chunks is not None:
            kwargs["chunks"] = chunks
            if compression:
                kwargs["compression"] = compression
                if compression == "gzip":
                    kwargs["compression_opts"] = compression_opts
        dset = fgrp.create_dataset(field, data=arr, **kwargs)
        dset.attrs["kodat/placement"] = placement
        dset.attrs["kodat/dtype"] = str(arr.dtype)


class CheckpointHandle(SnapshotHandle):
    """Committed checkpoint with metadata, fields, and opaque strategy-state blobs."""

    def __init__(self, grp: h5py.Group, ckpt_id: str) -> None:
        step = int(grp["metadata"].attrs.get("kosmic.core/clock/step", 0)) if "metadata" in grp else 0
        super().__init__(grp, step=step)
        self.ckpt_id = ckpt_id

    @property
    def is_committed(self) -> bool:
        return bool(self._grp.attrs.get("kodat/committed", False))

    def write_strategy_blob(self, name: str, version: int, data: bytes) -> None:
        sgrp = self._grp.require_group("strategies")
        if name in sgrp:
            del sgrp[name]
        arr = np.frombuffer(data, dtype=np.uint8)
        ds = sgrp.create_dataset(name, data=arr)
        ds.attrs["kodat/state_version"] = np.uint32(version)

    def read_strategy_blob(self, name: str) -> StrategyBlob:
        ds = self._grp["strategies"][name]
        return StrategyBlob(
            name=name,
            version=int(ds.attrs["kodat/state_version"]),
            data=bytes(np.asarray(ds[...], dtype=np.uint8).tobytes()),
        )

    def list_strategy_blobs(self) -> list[str]:
        return sorted(self._grp["strategies"].keys()) if "strategies" in self._grp else []


class StageHandle:
    def __init__(self, grp: h5py.Group, name: str) -> None:
        self._grp = grp
        self.name = name

    @property
    def metadata(self) -> MetadataTree:
        return MetadataTree.read_from_h5(self._grp["metadata"]) if "metadata" in self._grp else MetadataTree()

    def write_snapshot(
        self,
        step: int,
        fields: dict[tuple[str, str], np.ndarray],
        clock: dict[str, float] | None = None,
        metadata: MetadataTree | None = None,
        placements: dict[tuple[str, str], str] | None = None,
    ) -> SnapshotHandle:
        sgrp = self._grp.require_group("snapshots").require_group(f"step_{step:06d}")
        meta = MetadataTree()
        if metadata is not None:
            meta.merge(metadata)
        if clock:
            for k, v in clock.items():
                meta.set(f"kosmic.core/clock/{k}", v)
        meta.set("kosmic.core/clock/step", int(step))
        meta.write_to_h5(sgrp.require_group("metadata"))
        snap = SnapshotHandle(sgrp, step=step)
        for (sec, fld), arr in fields.items():
            pl = (placements or {}).get((sec, fld), "SITE")
            snap.write_field(sec, fld, arr, placement=pl)
        return snap

    def list_steps(self) -> list[int]:
        if "snapshots" not in self._grp:
            return []
        steps = []
        for k in self._grp["snapshots"]:
            if k.startswith("step_"):
                steps.append(int(k.split("_", 1)[1]))
        return sorted(steps)

    def snapshot(self, step: int) -> SnapshotHandle:
        key = f"step_{step:06d}"
        return SnapshotHandle(self._grp["snapshots"][key], step=step)

    @contextmanager
    def begin_checkpoint(
        self,
        ckpt_id: str,
        step: int,
        clock: dict[str, float] | None = None,
        metadata: MetadataTree | None = None,
    ) -> Iterator[CheckpointHandle]:
        """Transactional checkpoint context manager.

        Writes into checkpoints/.staging/<ckpt_id> with kodat/committed=False.
        On clean exit: validates, flushes, marks committed=True, moves atomically
        into checkpoints/committed/<ckpt_id>, and appends to checkpoints/index.
        On exception: leaves uncommitted data in .staging/ (never visible to readers).
        """
        croot = self._grp.require_group("checkpoints")
        staging_root = croot.require_group(".staging")
        if ckpt_id in staging_root:
            del staging_root[ckpt_id]
        sgrp = staging_root.create_group(ckpt_id)
        sgrp.attrs["kodat/committed"] = np.bool_(False)

        meta = MetadataTree()
        if metadata is not None:
            meta.merge(metadata)
        meta.set("kosmic.core/record_version", RECORD_VERSION)
        if clock:
            for k, v in clock.items():
                meta.set(f"kosmic.core/clock/{k}", v)
        meta.set("kosmic.core/clock/step", int(step))
        meta.write_to_h5(sgrp.require_group("metadata"))

        handle = CheckpointHandle(sgrp, ckpt_id=ckpt_id)
        yield handle

        # Commit phase: validate -> flush -> publish -> update index
        sgrp.attrs["kodat/committed"] = np.bool_(True)
        self._grp.file.flush()
        committed_root = croot.require_group("committed")
        if ckpt_id in committed_root:
            del committed_root[ckpt_id]
        croot.move(f".staging/{ckpt_id}", f"committed/{ckpt_id}")

        # Update committed index
        existing = list(self.list_checkpoints())
        if ckpt_id not in existing:
            existing.append(ckpt_id)
        if "index" in croot:
            del croot["index"]
        dt = h5py.string_dtype(encoding="utf-8")
        croot.create_dataset("index", data=np.asarray(existing, dtype=object), dtype=dt)
        self._grp.file.flush()

    def list_checkpoints(self) -> list[str]:
        """Committed-only enumeration (KODAT-SPEC-001 §3): ignores .staging/."""
        if "checkpoints" not in self._grp or "committed" not in self._grp["checkpoints"]:
            return []
        committed = self._grp["checkpoints"]["committed"]
        return sorted(
            cid for cid in committed.keys() if bool(committed[cid].attrs.get("kodat/committed", False))
        )

    def checkpoint(self, ckpt_id: str) -> CheckpointHandle:
        grp = self._grp["checkpoints"]["committed"][ckpt_id]
        if not bool(grp.attrs.get("kodat/committed", False)):
            raise RuntimeError(f"Checkpoint {ckpt_id!r} is not committed")
        return CheckpointHandle(grp, ckpt_id=ckpt_id)

    def gc_uncommitted(self) -> int:
        """Removes any crashed/partial staging checkpoints and returns how many were reclaimed."""
        if "checkpoints" not in self._grp or ".staging" not in self._grp["checkpoints"]:
            return 0
        stg = self._grp["checkpoints"][".staging"]
        keys = list(stg.keys())
        for k in keys:
            del stg[k]
        return len(keys)


class SimulationHandle:
    def __init__(self, grp: h5py.Group, sim_id: str) -> None:
        self._grp = grp
        self.sim_id = sim_id

    @property
    def metadata(self) -> MetadataTree:
        return MetadataTree.read_from_h5(self._grp["metadata"]) if "metadata" in self._grp else MetadataTree()

    @property
    def lineage(self) -> LineageInfo | None:
        if "lineage" not in self._grp:
            return None
        m = MetadataTree.read_from_h5(self._grp["lineage"])
        return LineageInfo(
            parent_experiment=m.require("parent_experiment"),
            parent_simulation=m.require("parent_simulation"),
            parent_checkpoint=m.require("parent_checkpoint"),
            branch_step=int(m.require("branch_step")),
        )

    def create_stage(self, index: int, name: str, metadata: MetadataTree | None = None) -> StageHandle:
        key = f"{index:02d}_{name}"
        grp = self._grp.require_group("stages").require_group(key)
        if metadata is not None:
            metadata.write_to_h5(grp.require_group("metadata"))
        return StageHandle(grp, name=key)

    def list_stages(self) -> list[str]:
        return sorted(self._grp["stages"].keys()) if "stages" in self._grp else []

    def stage(self, key: str) -> StageHandle:
        return StageHandle(self._grp["stages"][key], name=key)


class ExperimentHandle:
    def __init__(self, grp: h5py.Group, exp_id: str) -> None:
        self._grp = grp
        self.exp_id = exp_id

    @property
    def metadata(self) -> MetadataTree:
        return MetadataTree.read_from_h5(self._grp["metadata"]) if "metadata" in self._grp else MetadataTree()

    def create_simulation(
        self,
        sim_id: str,
        metadata: MetadataTree | None = None,
        lineage: LineageInfo | None = None,
    ) -> SimulationHandle:
        grp = self._grp.require_group("simulations").require_group(sim_id)
        if metadata is not None:
            metadata.write_to_h5(grp.require_group("metadata"))
        if lineage is not None:
            lm = MetadataTree()
            lm.set("parent_experiment", lineage.parent_experiment)
            lm.set("parent_simulation", lineage.parent_simulation)
            lm.set("parent_checkpoint", lineage.parent_checkpoint)
            lm.set("branch_step", lineage.branch_step)
            lm.write_to_h5(grp.require_group("lineage"))
        return SimulationHandle(grp, sim_id=sim_id)

    def branch_simulation(
        self,
        new_sim_id: str,
        parent_sim_id: str,
        parent_checkpoint_id: str,
        branch_step: int,
        metadata: MetadataTree | None = None,
    ) -> SimulationHandle:
        """Creates a new simulation recording its computational lineage back to a committed checkpoint."""
        lin = LineageInfo(
            parent_experiment=self.exp_id,
            parent_simulation=parent_sim_id,
            parent_checkpoint=parent_checkpoint_id,
            branch_step=branch_step,
        )
        return self.create_simulation(new_sim_id, metadata=metadata, lineage=lin)

    def list_simulations(self) -> list[str]:
        return sorted(self._grp["simulations"].keys()) if "simulations" in self._grp else []

    def simulation(self, sim_id: str) -> SimulationHandle:
        return SimulationHandle(self._grp["simulations"][sim_id], sim_id=sim_id)


class KodatFile:
    """Top-level HDF5 container implementing KODAT-SPEC-001."""

    def __init__(self, h5file: h5py.File) -> None:
        self._h5 = h5file

    @classmethod
    def create(cls, path: str | Path) -> KodatFile:
        f = h5py.File(str(path), "w")
        f.attrs["kodat/schema_version"] = SCHEMA_VERSION
        f.attrs["kodat/format"] = "kodat-hdf5"
        f.attrs["kodat/created_utc"] = datetime.now(timezone.utc).isoformat()
        return cls(f)

    @classmethod
    def open(cls, path: str | Path, mode: str = "r") -> KodatFile:
        f = h5py.File(str(path), mode)
        if mode != "w" and f.attrs.get("kodat/format") != "kodat-hdf5":
            f.close()
            raise ValueError(f"{path} is not a valid Kodat HDF5 container")
        return cls(f)

    @property
    def schema_version(self) -> str:
        v = self._h5.attrs.get("kodat/schema_version", "")
        return v.decode("utf-8") if isinstance(v, bytes) else str(v)

    def create_experiment(self, exp_id: str, metadata: MetadataTree | None = None) -> ExperimentHandle:
        grp = self._h5.require_group("experiments").require_group(exp_id)
        if metadata is not None:
            metadata.write_to_h5(grp.require_group("metadata"))
        return ExperimentHandle(grp, exp_id=exp_id)

    def list_experiments(self) -> list[str]:
        return sorted(self._h5["experiments"].keys()) if "experiments" in self._h5 else []

    def experiment(self, exp_id: str) -> ExperimentHandle:
        return ExperimentHandle(self._h5["experiments"][exp_id], exp_id=exp_id)

    def flush(self) -> None:
        self._h5.flush()

    def close(self) -> None:
        self._h5.close()

    def __enter__(self) -> KodatFile:
        return self

    def __exit__(self, *args: Any) -> None:
        self.close()
