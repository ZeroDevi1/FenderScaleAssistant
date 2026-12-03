import argparse
from pathlib import Path
import shutil
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


PROBE = Path(__file__).resolve().parent


def build(source, extension_id, package_name, script_files):
    output = PROBE.parent / "dist" / extension_id
    scripts = output / "scripts"
    scripts.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(dir=output) as staging:
        package = Path(staging) / package_name
        with ZipFile(package, "w") as archive:
            for name in script_files:
                member = ZipInfo(name)
                archive.writestr(member, (source / "scripts" / name).read_bytes(), ZIP_DEFLATED)

        shutil.copyfile(PROBE / "extension" / "installdata.xml", output / "installdata.xml")
        shutil.copyfile(source / "extension" / "metainfo.xml", output / "metainfo.xml")
        package.replace(scripts / package.name)

    print(output)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skin-experiment", action="store_true")
    if parser.parse_args().skin_experiment:
        build(PROBE / "skin-experiment", "fenderscaleassistant.skinprobe", "fenderscaleskinprobe.package",
              ("classfactory.xml", "metainfo.xml", "SkinProbe.js", "skin/skin.xml", "skin/key-probe.png"))
    else:
        build(PROBE, "fenderscaleassistant.probe", "fenderscaleprobe.package",
              ("classfactory.xml", "metainfo.xml", "FenderScaleProbe.js"))


if __name__ == "__main__":
    main()
