# KODAT-SPEC-001 — HDF5 Container & Transactional Checkpoint Specification (v1.0)

## 1. Hierarchy
```text
/                                    (attrs: kodat/schema_version="1.0", kodat/format="kodat-hdf5", kodat/created_utc)
└── experiments/<exp_id>/
    ├── metadata/                    (open MetadataTree as HDF5 attributes)
    └── simulations/<sim_id>/
        ├── metadata/                (open MetadataTree: kosmic.core/*, kosmic.cli/*, user/*)
        ├── lineage/                 (optional: parent_experiment, parent_simulation, parent_checkpoint, branch_step)
        └── stages/<stage_idx>_<stage_name>/
            ├── metadata/
            ├── snapshots/
            │   └── step_<06d>/
            │       ├── metadata/    (clock, decomposition, user metadata)
            │       └── fields/<sector>/<field>   (C-order dataset + TypeDescriptor attrs + Fletcher32 + gzip)
            └── checkpoints/
                ├── .staging/<ckpt_id>/           (uncommitted work-in-progress; ignored by readers)
                ├── committed/<ckpt_id>/          (atomically published checkpoints)
                │   ├── metadata/
                │   ├── fields/<sector>/<field>
                │   └── strategies/<name>         (opaque uint8 dataset + attr state_version)
                └── index                         (committed checkpoint IDs in commit order)
```

## 2. Canonical Field Layout
- Spatial fields (`SITE`, `CELL`): C-order shape `(extents[D-1], ..., extents[0])` (axis 0 fastest).
- Link fields (`LINK`): C-order shape `(extents[D-1], ..., extents[0], D)`.
- Homogeneous fields (`HOMOGENEOUS`): shape `(1,)`, written from rank 0 only.
- Complex values: `TypeDescriptor{FLOAT, 64, 2, "complex"}` stored as native HDF5 compound or trailing component dimension.
- All spatial datasets use chunking, gzip deflate compression, and Fletcher32 checksums.

## 3. Transactional Commit Protocol
1. Create staging group `checkpoints/.staging/<ckpt_id>` with `kodat/committed = false`.
2. Write metadata attributes, all field datasets, and all strategy-state blobs.
3. Validate required fields, shapes, checksums, and `record_version`; flush HDF5 file.
4. Set `kodat/committed = true`, atomically move `.staging/<ckpt_id>` $\rightarrow$ `committed/<ckpt_id>`, and append `<ckpt_id>` to `checkpoints/index`.
5. Readers enumerate **only** `checkpoints/committed/` where `kodat/committed == true`. Crashed or partial writes in `.staging/` are never visible and can be reclaimed via `gc_uncommitted()`.
