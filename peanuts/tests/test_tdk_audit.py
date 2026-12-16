"""Synthetic checks for the offline schema 6 cross-audit."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import tdk_audit as audit
import temporal_diagkit as tdk


def fixture():
    rows = []
    for p in range(1, 5):
        size = "800x450" if p == 1 else "1600x900"
        rows.append(("pass", dict(p=str(p), area=size, C0=f"{min(p,3)}/1/43/{size}/0/0/1")))
        if p in (2,3):
            wh = "800/450" if p == 2 else "1600/900"
            rows.append(("draw", dict(p=str(p), blend="0", test="0", write="0", indirect="0", fs="a")))
            rows.append(("edges", dict(p=str(p), stage="1", shader="a", count="1",
                                       unresolved="0", limited="0", b0=f"0/0/0/{p-1}/1/37/43/1/0/1/0/1/{wh}")))
        rows.append(("close", dict(p=str(p), discard="0", storage="0")))
    rows.append(("hud", dict(p="4", area=size, start="5", first="5", other_after="0",
                              serial="3", gen="1", mip="0", layer="0", layers="1", discard="0")))
    return rows


class TestAudit(unittest.TestCase):
    def chain(self, events):
        return audit.candidate_chain(events,"800x450","1600x900")

    def test_chain(self):
        rows = fixture()
        self.assertEqual(self.chain(rows),"observed")
        self.assertEqual(self.chain(rows[-1:]),"no_graph")
        self.assertNotEqual(self.chain(rows[2:]),"observed")
        rows[-1][1]["gen"]="2"
        self.assertNotEqual(self.chain(rows),"observed")

    def test_intervening_store(self):
        rows=fixture()
        rows.insert(2,("edges",dict(p="0",stage="5",count="1",limited="0",unresolved="0",
                                    b0="0/0/1/1/1/37/43/1/0/1/0/1/800/450")))
        self.assertNotEqual(self.chain(rows),"observed")

    def test_ambiguous(self):
        for kind,field,value in (("close","discard","1"),("hud","other_after","1"),
                                 ("draw","blend","1"),("edges","limited","1"),
                                 ("edges","b0","0/0/0/1/1/37/43/1/0/1/0/2/800/450")):
            rows=fixture()
            next(r for k,r in rows if k==kind)[field]=value
            self.assertNotEqual(self.chain(rows),"observed")

    def test_ties_and_no_overlap(self):
        pairs = {i:{"alt":dict(n=n,win=w,loss=l)}
                 for i,(n,w,l) in enumerate(((5,2,1),(5,1,2),(1,0,0),(0,0,0)))}
        self.assertEqual(audit.comparison(pairs,"alt"),dict(win=1,loss=1,tie=1,no_overlap=1))

    def test_mismatched_sources(self):
        with patch.object(audit,"load",side_effect=[({"temporal_schema":6},[1]),
                                                    ({"unverified_log":True},[2])]):
            with self.assertRaisesRegex(ValueError,"events differ"):
                audit.audit(None,None,"1600x900")

    def test_skipped_pairs_do_not_imply_lost_witnesses(self):
        for reason in ("cpu","reset","witness"):
            rows=[("motion",dict(phase="1",f="2",gate=reason))]
            with patch.object(tdk,"load",return_value=({"temporal_schema":6},rows)):
                issues=tdk.analyze(None)["coverage_issues"]
            self.assertIn("motion_1",issues)
            self.assertEqual("witness_1" in issues,reason=="witness")


if __name__=="__main__":
    unittest.main()
