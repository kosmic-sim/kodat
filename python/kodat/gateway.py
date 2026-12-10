from __future__ import annotations

from pathlib import Path
from typing import Any

import h5py
import numpy as np

from .container import KodatFile


class KodatGateway:
    """DataGateway adapter connecting Kodat HDF5 containers to kosmic-python measurements."""

    def __init__(
        self,
        uri: str | Path,
        experiment: str | None = None,
        simulation: str | None = None,
        stage: str | None = None,
    ) -> None:
        self._kf = KodatFile.open(uri, mode="r")
        exps = self._kf.list_experiments()
        exp_id = experiment or exps[0]
        exp = self._kf.experiment(exp_id)

        sims = exp.list_simulations()
        sim_id = simulation or sims[0]
        self._sim = exp.simulation(sim_id)

        stages = self._sim.list_stages()
        st_id = stage or stages[0]
        self._stage = self._sim.stage(st_id)

    @classmethod
    def probe(cls, uri: str | Path) -> bool:
        p = Path(uri)
        if not p.is_file():
            return False
        try:
            with h5py.File(str(p), "r") as f:
                return f.attrs.get("kodat/format") == "kodat-hdf5"
        except Exception:
            return False

    def metadata(self) -> dict[str, Any]:
        meta = self._sim.metadata.to_dict()
        # Derive `box` from kosmic.core/decomposition bounds if present
        lo = meta.get("kosmic.core/decomposition/domainLower")
        hi = meta.get("kosmic.core/decomposition/domainUpper")
        if lo is not None and hi is not None and "box" not in meta:
            meta["box"] = [float(b) - float(a) for a, b in zip(lo, hi)]
        return meta

    def steps(self) -> list[int]:
        return self._stage.list_steps()

    def clock(self, step: int) -> dict[str, float]:
        return self._stage.snapshot(step).clock

    def field(self, step: int, sector: str, name: str) -> np.ndarray:
        return self._stage.snapshot(step).field(sector, name)

    def close(self) -> None:
        self._kf.close()
