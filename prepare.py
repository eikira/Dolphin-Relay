#!/usr/bin/env python3
"""Downloads the matching Dolphin source and adds the relay to it.  Usage: prepare.py <folder>"""
import pathlib
import shutil
import subprocess
import sys

here = pathlib.Path(__file__).resolve().parent
target = pathlib.Path(sys.argv[1]).resolve()
tag = (here / "DOLPHIN_TAG").read_text().strip()
commit = (here / "DOLPHIN_COMMIT").read_text().strip()


def run(*command, cwd=None):
    print("+", *command, flush=True)
    subprocess.run(command, cwd=cwd, check=True)


run("git", "-c", "core.autocrlf=false", "clone", "--depth", "1", "--branch", tag,
    "https://github.com/dolphin-emu/dolphin.git", str(target))
run("git", "config", "core.autocrlf", "false", cwd=target)

head = subprocess.run(["git", "rev-parse", "HEAD"], cwd=target, check=True,
                      capture_output=True, text=True).stdout.strip()
# Players can only join if the relay is built from exactly the release they run.
if head != commit:
    sys.exit(f"Dolphin {tag} is at {head}, but DOLPHIN_COMMIT says {commit}.")

run("git", "submodule", "update", "--init", "--recursive", "--depth", "1", "--jobs", "8",
    cwd=target)
run("git", "apply", "--whitespace=nowarn", str(here / "patches" / "dolphin.patch"), cwd=target)
shutil.copytree(here / "relay", target / "Source" / "Core" / "DolphinRelay")
shutil.copy(here / "VERSION", target / "Source" / "Core" / "DolphinRelay" / "VERSION.txt")
# The changes stay uncommitted on purpose: a new commit would change the netplay version.
