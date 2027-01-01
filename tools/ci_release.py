#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Transfer packages only through draft Release assets, without Actions artifact/cache storage."""
import argparse,hashlib,json,os,subprocess,tempfile
from pathlib import Path
from ci_package_audit import PLATFORMS,audit
ROOT=Path(__file__).resolve().parents[1]
def gh(*args,check=True):
    result=subprocess.run(["gh",*map(str,args)],cwd=ROOT,check=False,capture_output=True,text=True)
    if check and result.returncode:
        raise RuntimeError(f"gh {args[0]} {args[1]} failed ({result.returncode}): {result.stderr.strip() or result.stdout.strip() or 'no diagnostic output'}")
    return result
def release(tag):
    return json.loads(gh("release","view",tag,"--json","tagName,isDraft,targetCommitish,assets,body").stdout)
def commit():
    return subprocess.check_output(["git","rev-parse","HEAD"],cwd=ROOT,text=True).strip()
def check_tag(tag):
    m=json.loads((ROOT/"openrac-mod.json").read_text(encoding="utf-8"))
    assert tag=="v"+m["version"]
    actual=subprocess.check_output(["git","rev-list","-n","1",tag],cwd=ROOT,text=True).strip()
    assert actual==commit()
    return m
def marker():
    return "<!-- openrac-ci-commit: "+commit()+" -->"
def owned_draft(tag):
    state=release(tag)
    assert state["isDraft"] and marker() in state["body"],"Draft commit marker mismatch"
    return state
def delete_receipt(tag,name):
    for attempt in range(1,4):
        state=owned_draft(tag)
        if not any(asset["name"]==name for asset in state["assets"]):
            return
        result=gh("release","delete-asset",tag,name,"--yes",check=False)
        if result.returncode==0:
            return
        state=owned_draft(tag)
        if not any(asset["name"]==name for asset in state["assets"]):
            return
        if attempt==3:
            raise RuntimeError(f"Unable to delete {name} from owned draft {tag} after {attempt} attempts; asset remains. gh stderr: {result.stderr.strip() or result.stdout.strip() or 'no diagnostic output'}")
def prepare(tag):
    m=check_tag(tag)
    existing=gh("release","view",tag,"--json","isDraft",check=False)
    if existing.returncode==0:
        assert json.loads(existing.stdout)["isDraft"],"Published releases are immutable"
        owned_draft(tag)
    else:
        assert "not found" in existing.stderr.lower() or "404" in existing.stderr,existing.stderr
        with tempfile.TemporaryDirectory(prefix="openrac-notes-") as tmp:
            notes=Path(tmp)/"notes.md"
            notes.write_text((ROOT/"RELEASE_NOTES.md").read_text(encoding="utf-8")+"\n"+marker()+"\n",encoding="utf-8")
            gh("release","create",tag,"--verify-tag","--draft","--target",commit(),
               "--title",f'{m["name"]} {tag}',"--notes-file",notes)
    print("Draft release ready: "+tag)
def upload(tag):
    m=check_tag(tag); state=release(tag)
    assert state["isDraft"] and marker() in state["body"]
    info=json.loads((ROOT/"build/ci-build.json").read_text(encoding="utf-8"))
    assert info["commit"]==commit() and info["version"]==m["version"] and info["platform"] in PLATFORMS
    archive=ROOT/"build/dist"/info["archive"]
    assert hashlib.sha256(archive.read_bytes()).hexdigest()==info["sha256"]
    receipt=ROOT/"build"/f'build-info-{info["platform"]}.json'
    receipt.write_text(json.dumps(info,indent=2)+"\n",encoding="utf-8")
    owned_draft(tag)
    gh("release","upload",tag,archive,receipt,"--clobber")
    print("Uploaded "+info["platform"]+" to draft "+tag)
def publish(tag):
    m=check_tag(tag); state=release(tag)
    assert state["isDraft"] and marker() in state["body"]
    with tempfile.TemporaryDirectory(prefix="openrac-release-") as tmp:
        directory=Path(tmp)
        gh("release","download",tag,"--dir",directory,"--pattern",f'{m["id"]}-{m["version"]}-*.zip',"--pattern","build-info-*.json")
        infos=[]
        for platform in PLATFORMS:
            info=json.loads((directory/f"build-info-{platform}.json").read_text(encoding="utf-8"))
            assert info["platform"]==platform and info["commit"]==commit()
            checked=audit(directory/info["archive"],platform,ROOT)
            assert checked["sha256"]==info["sha256"]
            assert info["tests"]["passed"]>0 and info["gameplayTested"] is False
            infos.append(info)
        assert len(list(directory.glob("*.zip")))==len(PLATFORMS)
        sums=directory/"SHA256SUMS"
        sums.write_text("".join(f'{i["sha256"]}  {i["archive"]}\n' for i in infos),encoding="utf-8")
        combined=directory/"BUILD-INFO.json"
        combined.write_text(json.dumps({"commit":commit(),"version":m["version"],"builds":infos},indent=2)+"\n",encoding="utf-8")
        owned_draft(tag)
        gh("release","upload",tag,sums,combined,"--clobber")
        for platform in PLATFORMS: delete_receipt(tag,f"build-info-{platform}.json")
        owned_draft(tag)
        gh("release","edit",tag,"--draft=false","--latest")
    print("Published all five verified platform archives for "+tag)
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("action",choices=("prepare","upload","publish")); p.add_argument("--tag",required=True)
    a=p.parse_args()
    assert os.environ.get("GITHUB_REPOSITORY_VISIBILITY","public")=="public"
    {"prepare":prepare,"upload":upload,"publish":publish}[a.action](a.tag)
