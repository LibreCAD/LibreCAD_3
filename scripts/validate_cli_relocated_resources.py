#!/usr/bin/env python3
"""Linux/macOS real-GL relocation test. Use marked disposable trees under /tmp.

The script temporarily renames the exact configured source and build trees;
never mark a real checkout or a build containing irreplaceable data.
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def check_glyph_pixels(rendered, control):
    # The fixture's fixed lines bound the text and determine the same view.
    # Only the glyph area may change when the text entity is removed.
    changed = []
    for i in range(18, len(rendered), 3):
        if rendered[i:i + 3] != control[i:i + 3]:
            pixel = (i - 18) // 3
            changed.append((pixel % 160, pixel // 160))
    if not changed or any(not (25 <= x <= 100 and 35 <= y <= 65) for x, y in changed):
        raise AssertionError("Expected localized glyph pixels in the fixed view")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("prefix", "fixture", "source", "build"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    source_input, build_input = args.source.absolute(), args.build.absolute()
    source, build = source_input.resolve(), build_input.resolve()
    tmp_root = Path("/tmp").resolve()
    for path in (source, build):
        if (not path.is_relative_to(tmp_root) or path == tmp_root or
                not (path / ".lc-resource-disposable").is_file()):
            raise SystemExit(f"Expected a marked disposable tree under /tmp: {path}")
    if source == build or source in build.parents or build in source.parents:
        raise SystemExit("Source and build must be separate disposable trees")
    build_exe = build / "bin/luacmdinterface"
    installed_exe = args.prefix / "bin/luacmdinterface"
    binary = installed_exe.read_bytes()
    for required in (str(build_input / "bin"),
                     str(source_input / "lcviewernoqt/painters/opengl/resources/shaders") + "/",
                     str(source_input / "lcviewernoqt/painters/opengl/resources/fonts") + "/"):
        if required.encode() + b"\0" not in binary:
            raise SystemExit(f"Configured path is not bound to installed executable: {required}")
    fixture = args.fixture.read_text()
    start, end = fixture.index("local text ="), fixture.index("entities:execute()")
    no_text = fixture[:start] + fixture[end:]
    environment = os.environ.copy()
    for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH", "DYLD_INSERT_LIBRARIES"):
        environment.pop(key, None)
    with tempfile.TemporaryDirectory(prefix="lc3-resources-") as tmp:
        root = Path(tmp)
        moved = root / "relocated install with spaces"
        shutil.copytree(args.prefix, moved, symlinks=True)
        assets = moved / "share/librecad/opengl"
        asset_files = {name: (assets / name).read_bytes() for name in
                       ("shaders/basic_shader.shader", "fonts/ABeeZee-Regular.otf")}
        script, control = root / "drawing with text.lua", root / "no text.lua"
        script.write_text(fixture)
        control.write_text(no_text)
        def render(exe, input_file, output):
            command = (["xvfb-run", "-a"] if sys.platform.startswith("linux") else [])
            command += [str(exe), "-i", input_file.as_uri(),
                       "-o", str(output), "-w", "160", "-h", "120"]
            return subprocess.run(command, capture_output=True, timeout=60, env=environment)
        def success(exe, input_file, output):
            result = render(exe, input_file, output)
            if result.returncode:
                raise AssertionError(f"Render failed: {result.returncode}\n{result.stdout!r} {result.stderr!r}")
            data = output.read_bytes()
            if len(data) != 18 + 160 * 120 * 3 or data[2] != 2:
                raise AssertionError("Expected a 160x120 uncompressed TGA")
            return data
        reference = success(build_exe, script, root / "reference.tga")
        without_text = success(build_exe, control, root / "no-text.tga")
        check_glyph_pixels(reference, without_text)
        # Move only explicitly marked disposable paths, and restore even on error.
        renamed = []
        try:
            for path in (source, build):
                hidden = path.with_name(path.name + ".lc-resource-hidden")
                if hidden.exists():
                    raise AssertionError(f"Refusing to overwrite {hidden}")
                path.rename(hidden)
                renamed.append((path, hidden))
            exe, out = moved / "bin/luacmdinterface", root / "actual.tga"
            actual = success(exe, script, out)
            if actual != reference:
                raise AssertionError("Relocated render differs from build-tree reference")
            # Keep the text entity and its bounds, but suppress its pixels. This
            # checks that removing the entity did not change the fitted view.
            shader = assets / "shaders/text_shader.shader"
            original = shader.read_text()
            expression = "out_Color = u_Color * sampled;"
            if original.count(expression) != 1:
                raise AssertionError("Unexpected text shader")
            shader.write_text(original.replace(expression, "out_Color = vec4(0.0);"))
            try:
                suppressed = success(exe, script, root / "suppressed-text.tga")
            finally:
                shader.write_text(original)
            if suppressed != without_text:
                raise AssertionError("No-text control changed the view or other pixels")
            link = root / "external cli link"
            link.symlink_to(exe)
            if success(link, script, root / "symlink.tga") != reference:
                raise AssertionError("Symlink render differs from build-tree reference")
            for asset in asset_files:
                path = assets / asset
                path.unlink()
                out.unlink(missing_ok=True)
                result = render(exe, script, out)
                output = result.stdout + result.stderr
                if (result.returncode != 1 or out.exists() or
                        b"Missing or unreadable OpenGL resource:" not in output or
                        path.name.encode() not in output):
                    raise AssertionError(f"Missing {asset} was not rejected: {result.returncode}\n{output!r}")
                path.write_bytes(asset_files[asset])
        finally:
            for path, hidden in reversed(renamed):
                hidden.rename(path)
        print("fixture sha256:", hashlib.sha256(fixture.encode()).hexdigest())
        print("build and relocated TGA sha256:", hashlib.sha256(reference).hexdigest())
        print("Symlink render matched; fixed-view glyph and suppressed-text controls passed; missing assets failed clearly")


if __name__ == "__main__":
    main()
