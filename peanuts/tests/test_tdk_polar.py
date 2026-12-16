import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"scripts"))
from tdk_nvncap import HEADER, CHUNK, inspect
from temporal_diagkit import resource_graph


def chunk(key, data=b"", codec=0):
    return CHUNK.pack(key, codec, len(data), len(data), 0, 0) + data


class TestPolar(unittest.TestCase):
    def test_bounded_scanner(self):
        header = HEADER.pack(b"NVNCAP\0\0", 1, 0)
        meta = chunk(b"HEAD", b"backend\tvulkan\niface\t101\nframe\t10\nenv\tprivate\n")
        tail = chunk(b"LAYT", b"fixture") + chunk(b"SUBM") + chunk(b"PRES") + chunk(b"END ")
        good = header + meta + tail
        with tempfile.TemporaryDirectory() as t:
            path = Path(t)/"fixture.nvncap"
            path.write_bytes(good)
            info = inspect(path)
            self.assertEqual(info["identity"]["frame"], "10")
            self.assertNotIn("private", json.dumps(info))
            for data in (good[:-1], good+b"x", header+meta+meta+tail,
                         header+meta+CHUNK.pack(b"TPIX", 0, 2**64-1, 2**64-1, 1, 0)+tail,
                         header+meta+chunk(b"TPIX", b"x", 1)+tail,
                         good.replace(b"101", b"102"), header+tail):
                path.write_bytes(data)
                with self.assertRaises(ValueError):
                    inspect(path)

    def test_versioned_views(self):
        def write(p, gen=7, discard=0):
            return [("pass", dict(f=1,p=p,C0=f"10/{gen}/43/640x360/0/0/1")),
                    ("close",dict(f=1,p=p,discard=discard,depth_update=0))]
        def read(levels=1, layer=0):
            return [("edges", dict(f=1,p=3,limited=0,unresolved=0,count=1,stage="1",
                                   shader="test",b0=f"2/0/0/10/7/37/37/1/0/{levels}/{layer}/1/640/360"))]
        graph = resource_graph(write(1)+read()+write(2)+read())
        self.assertEqual([x["epoch"] for x in graph["links"]], [1,2])
        self.assertEqual(graph["stats"]["view_change"], 2)
        for rows in (write(1,8)+read(), write(1)+read(2), write(1)+read(layer=1),
                     write(1)+write(2,discard=1)+read()):
            self.assertFalse(resource_graph(rows)["links"])


if __name__ == "__main__":
    unittest.main()
