#!/usr/bin/env python3
"""Copies the non-system libraries an app's executable needs into Contents/Frameworks.

References to Homebrew (or @rpath) libraries become @rpath/<name>, and the executable's rpath points to
Contents/Frameworks, so the app no longer needs Homebrew. Signatures are redone ad hoc afterwards.
Usage: tools/bundle_libs.py <path to .app>
"""
import os
import shutil
import subprocess
import sys

SEARCH = ["/opt/homebrew/lib"]


def deps(path):
    out = subprocess.run(["otool", "-L", path], check=True, capture_output=True, text=True).stdout
    names = [line.split(" (")[0].strip() for line in out.splitlines()[1:]]
    return [n for n in names if n.startswith("/opt/homebrew/") or n.startswith("@rpath/")]


def resolve(name):
    if name.startswith("@rpath/"):
        for d in SEARCH:
            candidate = os.path.join(d, name[len("@rpath/"):])
            if os.path.exists(candidate):
                return candidate
        sys.exit(f"cannot resolve {name}")
    return name


def run(*args):
    subprocess.run(args, check=True, capture_output=True)


def main():
    app = sys.argv[1]
    exe = os.path.join(app, "Contents", "MacOS", "ppcrecomp")
    frameworks = os.path.join(app, "Contents", "Frameworks")
    os.makedirs(frameworks, exist_ok=True)

    copied = {}  # library file name -> path inside the bundle
    pending = [exe]
    while pending:
        image = pending.pop()
        for name in deps(image):
            base = os.path.basename(name)
            if image != exe and base == os.path.basename(image):
                continue  # a library's own id
            if base not in copied:
                target = os.path.join(frameworks, base)
                shutil.copyfile(os.path.realpath(resolve(name)), target)
                os.chmod(target, 0o755)
                run("install_name_tool", "-id", f"@rpath/{base}", target)
                copied[base] = target
                pending.append(target)
            run("install_name_tool", "-change", name, f"@rpath/{base}", image)

    rpaths = subprocess.run(["otool", "-l", exe], check=True, capture_output=True, text=True).stdout
    for d in SEARCH:
        if f"path {d} " in rpaths:
            run("install_name_tool", "-delete_rpath", d, exe)
    if "@executable_path/../Frameworks" not in rpaths:
        run("install_name_tool", "-add_rpath", "@executable_path/../Frameworks", exe)

    for lib in copied.values():
        run("codesign", "--force", "--sign", "-", lib)
    print(f"{len(copied)} libraries bundled")


if __name__ == "__main__":
    main()
