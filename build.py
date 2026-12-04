import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


ROOT = Path(__file__).resolve().parent
EXT_ID = "fenderscaleassistant.scaleassistant"
PACKAGE_NAME = "fenderscaleassistant.package"
DLL_NAME = "FenderScaleAssistant.dll"

NATIVE_SOURCES = (
    "native/src/dllmain.cpp",
    "native/src/inline_hook.cpp",
    "native/src/scale_hooks.cpp",
    "native/src/state_sync.cpp",
)

SCRIPT_FILES = (
    "classfactory.xml",
    "metainfo.xml",
    "ScaleAssistant.js",
    "skin/skin.xml",
)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def find_vcvars64() -> Path:
    pf86 = os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")
    vswhere = Path(pf86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.exists():
        res = subprocess.run(
            [
                str(vswhere),
                "-latest",
                "-products", "*",
                "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property", "installationPath",
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        install_path = res.stdout.strip()
        if install_path:
            candidate = Path(install_path) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
            if candidate.exists():
                return candidate

    # 回退：在常见安装目录查找 vcvars64.bat
    for base in (Path(r"C:\Program Files\Microsoft Visual Studio"), Path(pf86) / "Microsoft Visual Studio"):
        if not base.exists():
            continue
        for candidate in sorted(base.glob("*/*/VC/Auxiliary/Build/vcvars64.bat"), reverse=True):
            if candidate.exists():
                return candidate

    raise FileNotFoundError("未找到 Visual Studio x64 MSVC 工具链 (vcvars64.bat)。")


def build_native_dll(output_dir: Path) -> Path:
    vcvars = find_vcvars64()
    plugin_dir = output_dir / "plugins" / "win_x64"
    plugin_dir.mkdir(parents=True, exist_ok=True)
    dll_out = plugin_dir / DLL_NAME

    sources = [str(ROOT / s) for s in NATIVE_SOURCES]
    with tempfile.TemporaryDirectory(prefix="fsa-build-") as tmp:
        tmp_path = Path(tmp)
        temp_dll = tmp_path / DLL_NAME
        bat_path = tmp_path / "build_dll.bat"
        cl_cmd = (
            f'cl /nologo /utf-8 /std:c++20 /O2 /W4 /EHsc /MD /LD '
            f'/DWIN32_LEAN_AND_MEAN /DNOMINMAX '
            f'/I"{ROOT / "native" / "src"}" '
            f'/Fo"{tmp_path}\\\\" '
            f'/Fe"{temp_dll}" '
            + " ".join(f'"{s}"' for s in sources)
            + " /link user32.lib shell32.lib ole32.lib version.lib"
        )
        bat_path.write_text(f'@echo off\r\ncall "{vcvars}" >nul || exit /b %errorlevel%\r\n{cl_cmd}\r\n', encoding="utf-8")
        print(f"[build] 使用 {vcvars} 编译 {DLL_NAME} ...")
        res = subprocess.run(["cmd.exe", "/d", "/c", str(bat_path)], cwd=tmp_path)
        if res.returncode != 0:
            raise RuntimeError(f"MSVC 编译失败，退出码 {res.returncode}")
        shutil.copyfile(temp_dll, dll_out)

    return dll_out


def build_scripts_package(output_dir: Path) -> Path:
    ext_src = ROOT / "extension"
    scripts_out = output_dir / "scripts"
    scripts_out.mkdir(parents=True, exist_ok=True)
    pkg_out = scripts_out / PACKAGE_NAME

    with tempfile.TemporaryDirectory(dir=output_dir) as staging:
        staged_pkg = Path(staging) / PACKAGE_NAME
        with ZipFile(staged_pkg, "w") as archive:
            for rel in SCRIPT_FILES:
                member = ZipInfo(rel)
                archive.writestr(member, (ext_src / "scripts" / rel).read_bytes(), ZIP_DEFLATED)
        shutil.copyfile(ext_src / "installdata.xml", output_dir / "installdata.xml")
        shutil.copyfile(ext_src / "metainfo.xml", output_dir / "metainfo.xml")
        staged_pkg.replace(pkg_out)

    return pkg_out


def build_release_zip(output_dir: Path, version: str, disable_log: bool = True) -> Path:
    zip_name = f"FenderScaleAssistant-{version}-win64-StudioPro-8.2.0.114903.zip"
    zip_path = output_dir.parent / zip_name
    with ZipFile(zip_path, "w", compression=ZIP_DEFLATED) as zf:
        for file_path in sorted(output_dir.rglob("*")):
            if file_path.is_file():
                if file_path.name == "disable_log" and not disable_log:
                    continue
                arcname = Path(EXT_ID) / file_path.relative_to(output_dir)
                zf.write(file_path, arcname.as_posix())
        if disable_log and not (output_dir / "disable_log").exists():
            zf.writestr(f"{EXT_ID}/disable_log", "1")
        for extra in ("README.md", "scripts/install.ps1", "scripts/uninstall.ps1"):
            extra_path = ROOT / extra
            if extra_path.exists():
                zf.write(extra_path, extra)
    return zip_path


def main() -> int:
    parser = argparse.ArgumentParser(description="构建 Fender Scale Assistant 扩展包")
    parser.add_argument("--scripts-only", action="store_true", help="仅重新打包脚本与 Skin，不编译原生 DLL")
    parser.add_argument("--release-zip", metavar="VERSION", help="同时生成可上传 GitHub Release 的二进制压缩包（如 v0.4.0，默认内置关闭日志标记）")
    parser.add_argument("--with-log", action="store_true", help="与 --release-zip 联用，在发布压缩包中保留日志输出（默认关闭以保证性能）")
    args = parser.parse_args()

    output_dir = ROOT / "dist" / EXT_ID
    output_dir.mkdir(parents=True, exist_ok=True)

    if not args.scripts_only:
        dll_path = build_native_dll(output_dir)
        print(f"[ok] Native DLL: {dll_path}")
        print(f"     SHA-256:    {sha256_file(dll_path)}")

    pkg_path = build_scripts_package(output_dir)
    print(f"[ok] Scripts:    {pkg_path}")
    print(f"     SHA-256:    {sha256_file(pkg_path)}")

    if args.release_zip:
        zip_path = build_release_zip(output_dir, args.release_zip, disable_log=not args.with_log)
        print(f"[ok] ReleaseZip: {zip_path} (log={'enabled' if args.with_log else 'disabled'})")
        print(f"     SHA-256:    {sha256_file(zip_path)}")

    print(f"[done] 扩展输出目录: {output_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
