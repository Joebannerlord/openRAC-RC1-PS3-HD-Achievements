#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build/test/audit one platform; Android has a separate Linux host test build."""
import argparse,json,os,re,subprocess,sys,xml.etree.ElementTree as ET
from pathlib import Path
from ci_package_audit import PLATFORMS,audit
ROOT=Path(__file__).resolve().parents[1]
def run(args,cwd=ROOT):
    print("+ "+" ".join(map(str,args)),flush=True)
    subprocess.run(list(map(str,args)),cwd=cwd,check=True)
def flags(platform):
    if platform=="android-arm64":
        ndk=Path(os.environ["ANDROID_NDK_HOME"])
        toolchain=ndk/"build/cmake/android.toolchain.cmake"
        assert toolchain.is_file()
        return [f"-DCMAKE_TOOLCHAIN_FILE={toolchain}","-DANDROID_ABI=arm64-v8a","-DANDROID_PLATFORM=android-28","-DANDROID_STL=c++_static"]
    if platform.startswith("macos-"):
        arch="arm64" if platform.endswith("arm64") else "x86_64"
        return [f"-DCMAKE_OSX_ARCHITECTURES={arch}","-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"]
    return []
def wrench_dependency(platform):
    spec=json.loads((ROOT/"ci-dependencies.json").read_text(encoding="utf-8"))["wrench"]
    assert re.fullmatch(r"[0-9a-f]{40}",spec["commit"])
    path=ROOT/".ci-deps/wrench"
    if not (path/".git").is_dir():
        path.mkdir(parents=True,exist_ok=True)
        run(["git","init",str(path)])
        run(["git","-C",str(path),"remote","add","origin",spec["repository"]])
        run(["git","-C",str(path),"-c","core.autocrlf=false","fetch","--depth=1","origin",spec["commit"]])
        run(["git","-C",str(path),"-c","core.autocrlf=false","checkout","--detach","FETCH_HEAD"])
    actual=subprocess.check_output(["git","-C",str(path),"rev-parse","HEAD"],text=True).strip()
    assert actual==spec["commit"]
    run([sys.executable,"-B","tools/fetch_sdk.py"],cwd=path)
    build=path/("build-"+platform)
    run(["cmake","-S",str(path),"-B",str(build),"-G","Ninja","-DCMAKE_BUILD_TYPE=Release","-DBUILD_TESTING=OFF",*flags(platform)])
    run(["cmake","--build",str(build),"--parallel","2"])
    manifests=list((build/"package").rglob("openrac-mod.json"))
    assert len(manifests)==1
    m=json.loads(manifests[0].read_text(encoding="utf-8"))
    library=manifests[0].parent/m["plugin"][platform]
    assert library.is_file(),library
    return library.resolve()
def build(platform,directory,tests,package):
    options=flags(platform)
    m=json.loads((ROOT/"openrac-mod.json").read_text(encoding="utf-8"))
    if m["id"]=="rac2-auto-gadgets":
        options.append(f"-DWRENCH_TEST_PLUGIN:FILEPATH={wrench_dependency(platform)}")
    run(["cmake","-S",".","-B",str(directory),"-G","Ninja","-DCMAKE_BUILD_TYPE=Release","-DBUILD_TESTING="+("ON" if tests else "OFF"),*options])
    run(["cmake","--build",str(directory),"--parallel","2"])
    result=None
    if tests:
        junit=(ROOT/directory/"ctest.xml").resolve()
        run(["ctest","--test-dir",str(directory),"--output-on-failure","--output-junit",str(junit)])
        t=ET.parse(junit); cases=t.findall(".//testcase")
        assert cases and not t.findall(".//failure") and not t.findall(".//error")
        result={"platform":platform,"passed":len(cases),"cases":[c.attrib["name"] for c in cases]}
    if package: run(["cmake","--build",str(directory),"--target","release_zip","--parallel","2"])
    return result
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--platform",choices=PLATFORMS,required=True)
    platform=p.parse_args().platform
    assert os.environ.get("GITHUB_REPOSITORY_VISIBILITY","public")=="public"
    run([sys.executable,"-B","tools/fetch_sdk.py"])
    if platform=="android-arm64":
        tests=build("linux-x86_64",Path("build-host"),True,False)
        build(platform,Path("build"),False,True)
        verification="Android cross-compile/package audit; separate Linux host tests"
    else:
        tests=build(platform,Path("build"),True,True)
        verification="Native offline CTest; no in-game playtest"
    archives=list((ROOT/"build/dist").glob(f"*-{platform}.zip"))
    assert len(archives)==1,archives
    result=audit(archives[0],platform,ROOT)
    result.update(commit=subprocess.check_output(["git","rev-parse","HEAD"],cwd=ROOT,text=True).strip(),
                  tests=tests,verification=verification,
                  sdk=json.loads((ROOT/"sdk.lock").read_text(encoding="utf-8"))["version"],
                  runUrl=os.environ.get("GITHUB_SERVER_URL","https://github.com")+"/"+os.environ.get("GITHUB_REPOSITORY","")+"/actions/runs/"+os.environ.get("GITHUB_RUN_ID",""),
                  gameplayTested=False)
    if platform=="android-arm64":
        result.update(ndk=os.environ["ANDROID_NDK_HOME"].replace("\\","/").rsplit("/",1)[-1],androidApi=28)
    (ROOT/"build/ci-build.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(json.dumps(result,indent=2))
if __name__=="__main__": main()
