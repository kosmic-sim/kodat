# Kodat (`kosmic-sim/kodat`)

**HDF5-based scientific data management, transactional checkpointing, and lineage persistence** — independently usable in C++20 and Python, with optional zero-overhead integration for `kosmic-core` and `kosmic-python`.

## Architecture
- **`cpp/schema/` (`kodat::schema`)**: Header-only C++20 contract with zero external dependencies (`TypeDescriptor`, `Serializable<T>`, `MetadataTree`, `FieldInfo`, `StrategyBlob`, `CheckpointRecord`).
- **`cpp/hdf5/` (`kodat::hdf5`)**: C++20 HDF5 container writer/reader implementing `KODAT-SPEC-001` (chunking, deflate compression, Fletcher32 checksums, hyperslab I/O, transactional checkpoint commits, and committed-only enumeration).
- **`cpp/adapters/kosmic/`**: Header-only `KodatRecorder` and checkpoint restore hooks conforming to `kosmic::core::stage::Recorder` and `CheckpointRecorder`.
- **`python/kodat/`**: Pure-Python `h5py` reader/writer implementing the exact `KODAT-SPEC-001` schema, transactional checkpoints, simulation branching/lineage, and `KodatGateway` for `kosmic-python`.

## Quickstart
```bash
# Python package
pip install -e .
python3 -m unittest discover -s tests/python -v

# C++20 schema (+ HDF5 if libhdf5-dev is installed)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```
