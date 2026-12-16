#!/usr/bin/env python3
"""Bounded inspection of Polar/Peanuts raw Android NVNCAP v1 containers.
Skip all game payloads. This cannot establish shader ABI or replay compatibility.
"""
import argparse
from collections import Counter
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import struct

HEADER = struct.Struct("<8sII")
CHUNK = struct.Struct("<4sIQQII")
TAGS = set("HEAD LAYT STAT REGN PADD PDIF POBJ TOBJ PROG DPOL SYNC TREG SREG TKND TPIX SEGM SUBM PRES PHSH LPIX".split())
SAFE = {"title", "build", "frame", "format", "chain", "vk_chain", "backend", "commit", "iface", "frames"}


def inspect(path):
    counts, sizes = Counter(), Counter()
    identity = {}
    layout = None
    with path.open("rb") as src:
        total = os.fstat(src.fileno()).st_size
        if total < HEADER.size or HEADER.unpack(src.read(HEADER.size)) != (b"NVNCAP\0\0", 1, 0):
            raise ValueError("cabeçalho NVNCAP v1 inválido")
        for i in range(250000):
            header = src.read(CHUNK.size)
            if len(header) != CHUNK.size:
                raise ValueError("chunk truncado ou END ausente")
            tag, codec, raw, stored, submit, pad = CHUNK.unpack(header)
            if codec != 0 or raw != stored or pad or stored > total-src.tell():
                raise ValueError("codec ou tamanho de chunk inválido")
            if tag == b"END ":
                if stored or submit or src.tell() != total:
                    raise ValueError("END inválido")
                break
            name = tag.decode("ascii")
            if name not in TAGS or (i == 0 and name != "HEAD"):
                raise ValueError("tag desconhecida ou HEAD ausente")
            counts[name] += 1
            sizes[name] += stored
            if name not in ("HEAD", "LAYT"):
                src.seek(stored, 1)
                continue
            if counts[name] != 1 or submit or not 0 < stored <= 1024*1024:
                raise ValueError("metadados duplicados ou inválidos")
            body = src.read(stored)
            if len(body) != stored:
                raise ValueError("metadados incompletos")
            if name == "LAYT":
                layout = sha256(body).hexdigest()
                continue
            for line in body.splitlines():
                key, sep, v = line.partition(b"\t")
                k = key.decode("ascii", "replace")
                if k not in SAFE:
                    continue
                if k in identity or not sep or not re.fullmatch(rb"[A-Za-z0-9_.+-]{1,128}", v):
                    raise ValueError("identificação inválida")
                identity[k] = v.decode("ascii")
        else:
            raise ValueError("limite de chunks excedido")
    if identity.get("backend") != "vulkan" or identity.get("iface") != "101":
        raise ValueError("esperado Vulkan iface 101")
    if not layout or counts["PRES"] != 1 or not counts["SUBM"]:
        raise ValueError("faltam layout, submissão ou apresentação")
    return dict(scope="container_only", identity=identity, layout_sha256=layout,
                file_bytes=total, chunk_count=counts, payload_bytes=sizes)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("capture", type=Path)
    try:
        print(json.dumps(inspect(cli.parse_args().capture), indent=2))
    except (OSError, ValueError, struct.error) as exc:
        cli.error(str(exc))
