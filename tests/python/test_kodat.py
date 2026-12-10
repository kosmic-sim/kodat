import tempfile
import unittest
from pathlib import Path

import numpy as np

import kodat


class TestKodat(unittest.TestCase):
    def test_metadata_tree_and_validation(self):
        m = kodat.MetadataTree()
        m.set("kosmic.core/clock/t", 2.5)
        m.set("kosmic.core/clock/step", 100)
        m.set("kosmic.cli/author", "amir")
        m.set("user/active", True)
        m.set("kosmic.core/decomposition/extents", [16, 16, 16])

        self.assertEqual(m.require("kosmic.cli/author"), "amir")
        sub = m.subtree("kosmic.core/clock")
        self.assertEqual(sub.require("t"), 2.5)
        self.assertEqual(sub.require("step"), 100)

        with self.assertRaises(ValueError):
            m.set("", 1.0)
        with self.assertRaises(ValueError):
            m.set("a//b", 1.0)
        with self.assertRaises(ValueError):
            m.set("bad key!", 1.0)

    def test_snapshots_checkpoints_transactional_commit_and_lineage(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "experiment.kodat"
            phi0 = np.random.default_rng(1).normal(size=(8, 8, 8))
            pi0 = np.zeros((8, 8, 8), dtype=np.float64)

            with kodat.KodatFile.create(path) as kf:
                exp_meta = kodat.MetadataTree().set("user/title", "Abelian-Higgs Test")
                exp = kf.create_experiment("exp01", metadata=exp_meta)

                sim_meta = (
                    kodat.MetadataTree()
                    .set("kosmic.core/decomposition/domainLower", [0.0, 0.0, 0.0])
                    .set("kosmic.core/decomposition/domainUpper", [8.0, 8.0, 8.0])
                )
                sim = exp.create_simulation("run01", metadata=sim_meta)
                st = sim.create_stage(0, "evolve")

                st.write_snapshot(
                    step=0,
                    fields={("scalar", "phi"): phi0, ("scalar", "pi"): pi0},
                    clock={"t": 0.0, "a": 1.0, "dt": 0.01},
                )

                # Committed checkpoint with strategy blob
                with st.begin_checkpoint("ckpt_000010", step=10, clock={"t": 0.1, "a": 1.0}) as ck:
                    ck.write_field("scalar", "phi", phi0 * 2.0)
                    ck.write_strategy_blob("AdaptiveDt", version=1, data=b"\x01\x02\x03\x04")

                # Simulated crash during checkpoint write -> must NOT appear in list_checkpoints()
                with self.assertRaises(RuntimeError):
                    with st.begin_checkpoint("ckpt_crashed", step=20, clock={"t": 0.2, "a": 1.0}) as ck:
                        ck.write_field("scalar", "phi", phi0)
                        raise RuntimeError("power loss")

                self.assertEqual(st.list_checkpoints(), ["ckpt_000010"])
                reclaimed = st.gc_uncommitted()
                self.assertEqual(reclaimed, 1)

                # Branch a new simulation from the committed checkpoint
                branch = exp.branch_simulation("run01_branch", "run01", "ckpt_000010", branch_step=10)
                self.assertEqual(branch.lineage.parent_checkpoint, "ckpt_000010")
                self.assertEqual(branch.lineage.branch_step, 10)

            # Reopen read-only and verify everything persisted with Fletcher32 + gzip
            with kodat.KodatFile.open(path, mode="r") as kf:
                self.assertEqual(kf.schema_version, kodat.SCHEMA_VERSION)
                st = kf.experiment("exp01").simulation("run01").stage("00_evolve")
                self.assertEqual(st.list_steps(), [0])
                snap = st.snapshot(0)
                np.testing.assert_allclose(snap.field("scalar", "phi"), phi0)
                self.assertEqual(snap.dataset("scalar", "phi").fletcher32, True)

                ck = st.checkpoint("ckpt_000010")
                self.assertTrue(ck.is_committed)
                np.testing.assert_allclose(ck.field("scalar", "phi"), phi0 * 2.0)
                blob = ck.read_strategy_blob("AdaptiveDt")
                self.assertEqual(blob.version, 1)
                self.assertEqual(blob.data, b"\x01\x02\x03\x04")

            # Verify KodatGateway
            self.assertTrue(kodat.KodatGateway.probe(path))
            gw = kodat.KodatGateway(path)
            self.assertEqual(gw.steps(), [0])
            self.assertEqual(gw.metadata()["box"], [8.0, 8.0, 8.0])
            np.testing.assert_allclose(gw.field(0, "scalar", "phi"), phi0)
            gw.close()


if __name__ == "__main__":
    unittest.main()
