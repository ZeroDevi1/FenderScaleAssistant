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
sys.path.insert(0, str(ROOT / "tools"))

from mod_builder import (  # noqa: E402
    build_classfactory_xml,
    build_combined_js,
    build_composed_skin,
    collect_native_sources,
    discover_mods,
)

EXT_ID = "studioonemodframework.core"
PACKAGE_NAME = "studioonemodframework.package"
DLL_NAME = "StudioOneModFramework.dll"
JS_ENTRY_NAME = "StudioOneModFramework.js"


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

    for base in (Path(r"C:\Program Files\Microsoft Visual Studio"), Path(pf86) / "Microsoft Visual Studio"):
        if not base.exists():
            continue
        for candidate in sorted(base.glob("*/*/VC/Auxiliary/Build/vcvars64.bat"), reverse=True):
            if candidate.exists():
                return candidate

    raise FileNotFoundError("未找到 Visual Studio x64 MSVC 工具链 (vcvars64.bat)。")


def build_native_dll(output_dir: Path, mod_specs: list[dict]) -> Path:
    vcvars = find_vcvars64()
    plugin_dir = output_dir / "plugins" / "win_x64"
    plugin_dir.mkdir(parents=True, exist_ok=True)
    dll_out = plugin_dir / DLL_NAME

    minhook_c, cpp_sources = collect_native_sources(ROOT, mod_specs)
    framework_inc = ROOT / "framework/native/include"
    minhook_inc = ROOT / "framework/native/third_party/minhook/include"

    with tempfile.TemporaryDirectory(prefix="somf-build-") as tmp:
        tmp_path = Path(tmp)
        temp_dll = tmp_path / DLL_NAME
        bat_path = tmp_path / "build_dll.bat"

        # 1. 编译 vendored MinHook C 源码（/W3 避免第三方代码触发 /W4 噪音）
        mh_objs = []
        mh_cmds = []
        for idx, c_src in enumerate(minhook_c):
            obj = tmp_path / f"mh_{idx}_{c_src.stem}.obj"
            mh_objs.append(obj)
            mh_cmds.append(
                f'cl /nologo /c /O2 /W3 /MD /DWIN32_LEAN_AND_MEAN /DNOMINMAX '
                f'/I"{minhook_inc}" /Fo"{obj}" "{c_src}"\r\n'
                f'if errorlevel 1 exit /b 1'
            )

        # 2. 编译框架核心 + 所有启用 Mod 的 C++20 源码（严格 /W4）
        cpp_objs = []
        cpp_cmds = []
        for idx, cpp_src in enumerate(cpp_sources):
            obj = tmp_path / f"cpp_{idx}_{cpp_src.stem}.obj"
            cpp_objs.append(obj)
            cpp_cmds.append(
                f'cl /nologo /c /utf-8 /std:c++20 /O2 /W4 /EHsc /MD '
                f'/DWIN32_LEAN_AND_MEAN /DNOMINMAX '
                f'/I"{framework_inc}" /I"{minhook_inc}" '
                f'/Fo"{obj}" "{cpp_src}"\r\n'
                f'if errorlevel 1 exit /b 1'
            )

        all_objs = " ".join(f'"{o}"' for o in (mh_objs + cpp_objs))
        link_cmd = (
            f'link /nologo /DLL /OUT:"{temp_dll}" {all_objs} '
            f'user32.lib shell32.lib ole32.lib version.lib\r\n'
            f'if errorlevel 1 exit /b 1'
        )

        script_lines = [
            "@echo off",
            f'call "{vcvars}" >nul || exit /b %errorlevel%',
            *mh_cmds,
            *cpp_cmds,
            link_cmd,
        ]
        bat_path.write_text("\r\n".join(script_lines) + "\r\n", encoding="utf-8")

        print(f"[build] 使用 {vcvars} 编译 {DLL_NAME} ({len(cpp_sources)} C++ 单元 + MinHook v1.3.4) ...")
        res = subprocess.run(["cmd.exe", "/d", "/c", str(bat_path)], cwd=tmp_path)
        if res.returncode != 0:
            raise RuntimeError(f"MSVC 编译失败，退出码 {res.returncode}")
        shutil.copyfile(temp_dll, dll_out)

    return dll_out


def build_scripts_package(output_dir: Path, mod_specs: list[dict], dump_generated: Path | None = None) -> Path:
    ext_tpl = ROOT / "framework/extension"
    scripts_out = output_dir / "scripts"
    scripts_out.mkdir(parents=True, exist_ok=True)
    pkg_out = scripts_out / PACKAGE_NAME

    combined_js = build_combined_js(ROOT, mod_specs)
    classfactory_xml = build_classfactory_xml(mod_specs)
    composed_skin = build_composed_skin(ROOT, mod_specs)
    scripts_meta = (ext_tpl / "scripts/metainfo.xml").read_bytes()

    if dump_generated is not None:
        dump_generated.mkdir(parents=True, exist_ok=True)
        (dump_generated / JS_ENTRY_NAME).write_text(combined_js, encoding="utf-8")
        (dump_generated / "classfactory.xml").write_text(classfactory_xml, encoding="utf-8")
        (dump_generated / "skin.xml").write_text(composed_skin, encoding="utf-8")

    with tempfile.TemporaryDirectory(dir=output_dir) as staging:
        staged_pkg = Path(staging) / PACKAGE_NAME
        with ZipFile(staged_pkg, "w") as archive:
            entries = (
                ("classfactory.xml", classfactory_xml.encode("utf-8")),
                ("metainfo.xml", scripts_meta),
                (JS_ENTRY_NAME, combined_js.encode("utf-8")),
                ("skin/skin.xml", composed_skin.encode("utf-8")),
            )
            for rel, payload in entries:
                archive.writestr(ZipInfo(rel), payload, ZIP_DEFLATED)

        shutil.copyfile(ext_tpl / "installdata.xml", output_dir / "installdata.xml")
        shutil.copyfile(ext_tpl / "metainfo.xml", output_dir / "metainfo.xml")
        staged_pkg.replace(pkg_out)

    return pkg_out


def build_release_zip(output_dir: Path, version: str, disable_log: bool = True) -> Path:
    zip_name = f"StudioOneModFramework-{version}-win64-StudioPro-8.2.0.114903.zip"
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
    parser = argparse.ArgumentParser(description="构建 Studio One Mod Framework 扩展包")
    parser.add_argument("--scripts-only", action="store_true", help="仅重新合成与打包脚本和 Skin，不编译原生 DLL")
    parser.add_argument("--mods", nargs="*", help="仅构建指定 Mod ID 列表（默认全部启用 Mod）")
    parser.add_argument("--dump-generated", metavar="DIR", help="输出合成后的 JS / XML / Skin 到指定目录以便审查或 lint")
    parser.add_argument("--release-zip", metavar="VERSION", help="同时生成可上传 GitHub Release 的二进制压缩包（如 v1.0.0）")
    parser.add_argument("--with-log", action="store_true", help="与 --release-zip 联用，保留诊断日志输出（默认关闭）")
    args = parser.parse_args()

    mod_specs = discover_mods(ROOT / "mods", args.mods)
    if not mod_specs:
        raise RuntimeError("未发现任何可构建的 Mod（请检查 mods/*/mod.json）")

    print("[mods] 已发现启用 Mod: " + ", ".join(f"{m['id']} (p={m.get('priority', 100)})" for m in mod_specs))

    output_dir = ROOT / "dist" / EXT_ID
    output_dir.mkdir(parents=True, exist_ok=True)

    if not args.scripts_only:
        dll_path = build_native_dll(output_dir, mod_specs)
        print(f"[ok] Native DLL: {dll_path}")
        print(f"     SHA-256:    {sha256_file(dll_path)}")

    dump_dir = Path(args.dump_generated) if args.dump_generated else None
    pkg_path = build_scripts_package(output_dir, mod_specs, dump_generated=dump_dir)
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
