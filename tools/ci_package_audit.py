#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate a platform ZIP without executing its native library."""
import argparse, hashlib, json, struct
from pathlib import Path, PurePosixPath
from zipfile import ZipFile
PLATFORMS=("windows-x86_64","linux-x86_64","macos-x86_64","macos-arm64","android-arm64")
def architecture(data,platform):
    if platform.startswith("windows-"):
        assert data[:2]==b"MZ"
        at=struct.unpack_from("<I",data,0x3c)[0]
        assert data[at:at+4]==b"PE\0\0" and struct.unpack_from("<H",data,at+4)[0]==0x8664
    elif platform.startswith(("linux-","android-")):
        assert data[:6]==b"\x7fELF\x02\x01"
        assert struct.unpack_from("<H",data,16)[0]==3
        assert struct.unpack_from("<H",data,18)[0]==(183 if platform=="android-arm64" else 62)
    else:
        assert data[:4]==b"\xcf\xfa\xed\xfe"
        assert struct.unpack_from("<I",data,4)[0]==(0x0100000c if platform=="macos-arm64" else 0x01000007)
def audit(archive,platform,source):
    archive,source=Path(archive),Path(source)
    expected=json.loads((source/"openrac-mod.json").read_text(encoding="utf-8"))
    assert platform in PLATFORMS
    assert archive.name==f'{expected["id"]}-{expected["version"]}-{platform}.zip'
    result={"archive":archive.name,"platform":platform,"id":expected["id"],"version":expected["version"],
            "sha256":hashlib.sha256(archive.read_bytes()).hexdigest()}
    with ZipFile(archive) as z:
        assert z.testzip() is None
        names=z.namelist()
        assert len(names)==len(set(names))
        for name in names:
            p=PurePosixPath(name)
            assert not p.is_absolute() and ".." not in p.parts and "\\" not in name
        manifests=[n for n in names if PurePosixPath(n).name=="openrac-mod.json"]
        assert len(manifests)==1
        prefix=manifests[0][:-len("openrac-mod.json")]
        def read(name): return z.read(prefix+name)
        manifest=json.loads(read("openrac-mod.json").decode("utf-8"))
        assert manifest["id"]==expected["id"] and manifest["version"]==expected["version"]
        assert {k:v for k,v in manifest.items() if k!="plugin"}=={k:v for k,v in expected.items() if k!="plugin"}, "Manifest metadata changed during packaging"
        assert set(manifest["plugin"])=={platform}
        assert manifest["plugin"][platform]==expected["plugin"][platform]
        libraries={n for n in names if n.startswith(prefix+"lib/") and not n.endswith("/")}
        assert libraries=={prefix+manifest["plugin"][platform]}, "Unexpected packaged libraries"
        binary=read(manifest["plugin"][platform])
        assert len(binary)>4096
        architecture(binary,platform)
        result.update(library=manifest["plugin"][platform],librarySha256=hashlib.sha256(binary).hexdigest())
        assert any(PurePosixPath(n).name.startswith("LICENSE") for n in names)
        if (source/"ui/icons/index.json").exists():
            catalog=json.loads(read("ui/catalog.json").decode("utf-8"))
            ids=[t["id"] for t in catalog["trophies"]]
            indexed=json.loads(read("ui/icons/index.json").decode("utf-8"))
            original=json.loads((source/"ui/icons/index.json").read_text(encoding="utf-8"))
            pngs={PurePosixPath(n).stem for n in names if n.startswith(prefix+"ui/icons/") and n.endswith(".png")}
            assert len(ids)==len(set(ids))==len(indexed)
            assert set(ids)==set(indexed)==set(original)==pngs
            for trophy in ids:
                name=f"ui/icons/{trophy}.png"
                image=read(name)
                assert image[:8]==b"\x89PNG\r\n\x1a\n" and image==(source/name).read_bytes()
            fonts=list((source/"ui").glob("*.woff2"))+list((source/"ui").glob("*.ttf"))
            assert fonts
            for font in fonts: assert read("ui/"+font.name)==font.read_bytes()
            for required in ("ui/ARTWORK.md","ui/LICENSE-Audiowide.txt"): assert read(required)
            for item in (source/"ui").rglob("*"):
                if not item.is_file(): continue
                relative=item.relative_to(source).as_posix()
                packed=read(relative)
                original_bytes=item.read_bytes()
                if item.suffix in (".html",".js",".css",".json",".md",".txt"):
                    assert packed.replace(b"\r\n",b"\n")==original_bytes.replace(b"\r\n",b"\n"), relative
                else:
                    assert packed==original_bytes, relative
            chime=read("ui/audio/trophy-chime.wav")
            assert chime[:4]==b"RIFF" and chime[8:12]==b"WAVE" and len(chime)>44
            result.update(trophies=len(ids),ps3Artwork="source-identical",fonts=[f.name for f in fonts],viewerAssets="source-identical",chime="present")
        assert not any(PurePosixPath(n).name in ("progress.json","trophies.json","achievements.json") for n in names)
    result.update(crc="pass",architecture="pass")
    return result
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive",type=Path)
    p.add_argument("--platform",choices=PLATFORMS,required=True)
    p.add_argument("--source",type=Path,default=Path(__file__).resolve().parents[1])
    a=p.parse_args()
    print(json.dumps(audit(a.archive,a.platform,a.source),indent=2))
