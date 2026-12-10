from __future__ import annotations

import re
from typing import Any

import h5py
import numpy as np

_SEG_RE = re.compile(r"^[A-Za-z0-9._-]+$")


def validate_key(key: str) -> None:
    if not key:
        raise ValueError("MetadataTree: empty key")
    for seg in key.split("/"):
        if not seg or not _SEG_RE.match(seg):
            raise ValueError(f"MetadataTree: invalid path segment {seg!r} in key {key!r}")


class MetadataTree:
    """Open namespaced metadata map mirroring kodat::schema::MetadataTree."""

    def __init__(self, entries: dict[str, Any] | None = None) -> None:
        self._entries: dict[str, Any] = {}
        if entries:
            for k, v in entries.items():
                self.set(k, v)

    def set(self, key: str, value: Any) -> MetadataTree:
        validate_key(key)
        if isinstance(value, bool):
            self._entries[key] = bool(value)
        elif isinstance(value, (int, np.integer)):
            self._entries[key] = int(value)
        elif isinstance(value, (float, np.floating)):
            self._entries[key] = float(value)
        elif isinstance(value, str):
            self._entries[key] = str(value)
        elif isinstance(value, (list, tuple, np.ndarray)):
            arr = list(value)
            if not arr:
                self._entries[key] = []
            elif all(isinstance(x, str) for x in arr):
                self._entries[key] = [str(x) for x in arr]
            elif all(isinstance(x, (int, np.integer)) and not isinstance(x, bool) for x in arr):
                self._entries[key] = [int(x) for x in arr]
            elif all(isinstance(x, (int, float, np.number)) and not isinstance(x, bool) for x in arr):
                self._entries[key] = [float(x) for x in arr]
            else:
                raise TypeError(f"Unsupported metadata array element types for key {key!r}")
        else:
            raise TypeError(f"Unsupported metadata value type {type(value).__name__} for key {key!r}")
        return self

    def get(self, key: str, default: Any = None) -> Any:
        return self._entries.get(key, default)

    def require(self, key: str) -> Any:
        if key not in self._entries:
            raise KeyError(f"MetadataTree: missing key {key!r}")
        return self._entries[key]

    def contains(self, key: str) -> bool:
        return key in self._entries

    def merge(self, other: MetadataTree, prefix: str = "") -> MetadataTree:
        if prefix:
            validate_key(prefix)
        for k, v in other._entries.items():
            full = f"{prefix}/{k}" if prefix else k
            self._entries[full] = v
        return self

    def subtree(self, prefix: str) -> MetadataTree:
        validate_key(prefix)
        head = prefix + "/"
        return MetadataTree({k[len(head):]: v for k, v in self._entries.items() if k.startswith(head)})

    def to_dict(self) -> dict[str, Any]:
        return dict(self._entries)

    def __len__(self) -> int:
        return len(self._entries)

    def __eq__(self, other: object) -> bool:
        return isinstance(other, MetadataTree) and self._entries == other._entries

    def write_to_h5(self, group: h5py.Group) -> None:
        for k, v in self._entries.items():
            if isinstance(v, list):
                if v and isinstance(v[0], str):
                    dt = h5py.string_dtype(encoding="utf-8")
                    group.attrs.create(k, np.asarray(v, dtype=object), dtype=dt)
                elif v and isinstance(v[0], int):
                    group.attrs[k] = np.asarray(v, dtype=np.int64)
                else:
                    group.attrs[k] = np.asarray(v, dtype=np.float64)
            elif isinstance(v, bool):
                group.attrs[k] = np.bool_(v)
            elif isinstance(v, int):
                group.attrs[k] = np.int64(v)
            elif isinstance(v, float):
                group.attrs[k] = np.float64(v)
            elif isinstance(v, str):
                group.attrs[k] = v

    @classmethod
    def read_from_h5(cls, group: h5py.Group) -> MetadataTree:
        tree = cls()
        for k, raw in group.attrs.items():
            if isinstance(raw, (np.bool_, bool)):
                tree._entries[k] = bool(raw)
            elif isinstance(raw, (np.integer, int)):
                tree._entries[k] = int(raw)
            elif isinstance(raw, (np.floating, float)):
                tree._entries[k] = float(raw)
            elif isinstance(raw, (bytes, np.bytes_)):
                tree._entries[k] = raw.decode("utf-8")
            elif isinstance(raw, str):
                tree._entries[k] = raw
            elif isinstance(raw, np.ndarray):
                if raw.dtype.kind in ("S", "U", "O"):
                    tree._entries[k] = [x.decode("utf-8") if isinstance(x, bytes) else str(x) for x in raw.tolist()]
                elif np.issubdtype(raw.dtype, np.integer):
                    tree._entries[k] = [int(x) for x in raw.tolist()]
                else:
                    tree._entries[k] = [float(x) for x in raw.tolist()]
        return tree
