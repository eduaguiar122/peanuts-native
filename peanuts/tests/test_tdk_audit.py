"""Synthetic checks for the offline temporal cross-audit."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import tdk_audit as audit
import tdk_centers as centers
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

    def test_sparse_camera(self):
        # Columns of the identity with a clip-space translation.
        cols=[[1,0,0,0],[0,1,0,0],[0,0,1,0],[.025,.05,0,1]]
        for flip in (False,True):
            x,y=centers.project(cols,800,450,flip,22,0xffffff)
            self.assertAlmostEqual(x,10)
            self.assertAlmostEqual(y,-11.25 if flip else 11.25)
        self.assertIsNone(centers.project(cols,800,450,False,22,0))
        cols[3][0]=2
        self.assertIsNone(centers.project(cols,800,450,False,22,1))

    def test_voters_before_anchor(self):
        pose=dict(motion_pass="6",zsubmit="5")
        desc=dict(f="1",gpu="done",candidates="1",vp_offset="0",vs="abc",submit="4",**{"pass":"6"})
        rows=[("ubo",desc),("ubo",desc),("ubo",dict(desc,vs="def")),
              ("ubo",dict(desc,vs="fed",submit="6")),("ubo",dict(desc,vs="aaa",**{"pass":"7"}))]
        self.assertEqual(tdk.gpu_voters({("pose",1):pose},rows)[1],{"abc","def"})

    def test_depth_span(self):
        pose=dict(motion_pass="3",last_write="5",p="6",reverse="1",vk="129",discontinuity="0")
        keys={("pose",9):pose,("frame",9):dict(status="recorded")}
        # The first seven centers cover every depth class, including a zero transition.
        pairs=[(0,0),(0,100),(100,0),(100,100),(100000,98833),(100000,1000010),(100000,98832)]
        data="".join(f"{x:06x}{y:06x}" for x,y in pairs)+"000000000000"*38
        r=dict(f="9",gate="ok",early="3",last_write="5",late="6",d24=data,
               clear="3639",appeared="1",gone="1",equal="1",small="1",nearer="1",farther="1",
               centers="cagesnf"+"c"*38)
        with self.assertRaisesRegex(ValueError,"pass order"):
            tdk.depth_spans([("depth_span",dict(r,last_write="3"))],
                            {**keys,("pose",9):dict(pose,last_write="3")})
        rows=[("depth_span",r)]
        self.assertEqual(tdk.depth_spans(rows,keys)["grids"][9],r["centers"])
        with self.assertRaises(ValueError):
            tdk.depth_spans(rows*2,keys)
        for k,v in (("d24",data[:-1]),("late","2"),("clear","0"),("centers","e"*45)):
            with self.assertRaises(ValueError):
                tdk.depth_spans([("depth_span",dict(r,**{k:v}))],keys)

    def scene(self):
        events=fixture()
        for _,r in events:
            r["p"]=str(int(r["p"])+5)
        depth=[]
        for n in range(3,6):
            depth.extend([("pass",dict(p=str(n),area="800x450",D0="7/2/129/800x450/0/0/1")),
                          ("close",dict(p=str(n),storage="0",zwrite=str(int(n==4))))])
        events=depth+events
        path={}
        self.assertEqual(audit.candidate_chain(events,"800x450","1600x900",path),"observed")
        # Completion order is independent of render order.
        for n,color in ((9,"000004"),(8,"000000")):
            events.append(("color",dict(p=str(n),rect="1600x900",vk="43",channels="4",
                                        valid="45",slot="0",serial="3",gen="1",layer="0",
                                        rgb=color+"000000"*44)))
        return events,path

    def pose(self, late="5"):
        return dict(p=late,motion_pass="3",last_write="4",vk="129",serial="7",gen="2",rect="800x450",layer="0")

    def test_depth_graph_conflicts(self):
        events,path=self.scene()
        def gate(rows):
            return audit.scene_alignment(rows,self.pose(),path,"e"*45)[0]
        self.assertEqual(gate(events[1:]),"depth_graph_gap")
        self.assertEqual(gate(events[:2]+events),"depth_graph_gap")
        events[3][1]["zwrite"]="0"
        self.assertEqual(gate(events),"depth_write")
        events[2][1]["D0"]="7/3/129/800x450/0/0/1"
        self.assertEqual(gate(events),"depth_view")

    def test_ordered_color(self):
        events,path=self.scene()
        gate,stats=audit.scene_alignment(events,self.pose(),path,"n"+"e"*44)
        self.assertEqual(gate,"ordered_samples")
        self.assertEqual(stats["points"],45)
        self.assertEqual(stats["both_changed"],1)
        self.assertEqual(stats["max_code_step_sum"],4)
        self.assertEqual(stats["returned_to_base"],0)

    def test_ambiguous_color(self):
        events,path=self.scene()
        def gate(rows,late="5",grid="e"*45):
            return audit.scene_alignment(rows,self.pose(late),path,grid)[0]
        self.assertEqual(gate(events,late="6"),"depth_not_before_scene")
        self.assertEqual(gate(events,grid=None),"depth_unavailable")
        for variant in (events[:-1],events+[events[-1]]):
            self.assertEqual(gate(variant),"missing_or_duplicate_color")
        for k,v in (("gen","4"),("layer","2"),("serial","8"),("vk","37"),("rgb","00")):
            self.assertEqual(gate(events[:-1]+[("color",dict(events[-1][1],**{k:v}))]),"invalid_color")
        events.insert(-5,("edges",dict(stage="5",limited="0",unresolved="0",count="1",
                                       b0="1/0/1/3/1/37/43/1/0/1/0/1/1600/900")))
        self.assertEqual(gate(events),"intervening_write")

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
                audit.audit(None,"log","1600x900")

    def test_skipped_pairs_do_not_imply_lost_witnesses(self):
        for reason in ("cpu","reset","witness"):
            rows=[("motion",dict(phase="1",f="2",gate=reason))]
            with patch.object(tdk,"load",return_value=({"temporal_schema":6},rows)):
                issues=tdk.analyze(None)["coverage_issues"]
            self.assertIn("motion_1",issues)
            self.assertEqual("witness_1" in issues,reason=="witness")


if __name__=="__main__":
    unittest.main()
