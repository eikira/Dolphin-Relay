"""Runs the relay against Dolphin's own netplay client.  Usage: run_tests.py <relay-test> <folder>"""
import pathlib
import shutil
import subprocess
import sys

here = pathlib.Path(__file__).resolve().parent
program = pathlib.Path(sys.argv[1]).resolve()
work = pathlib.Path(sys.argv[2]).resolve()
shutil.rmtree(work, ignore_errors=True)
games = work / "games"
subprocess.run([sys.executable, here / "make_test_games.py", games], check=True)


def run(name, *arguments):
    print(f"=== {name}", flush=True)
    subprocess.run([program, work / name, *arguments], check=True, timeout=300)


run("dol", games / "test.dol")
run("gamecube", games / "test-gc.iso")
saves = []
for name, title in (("save", "00010000525a5a50"), ("other-save", "0001000052515150")):
    run(name, games / "test-wii.iso", "makesave", title)
    saves.append(next((work / name / "export").rglob("data.bin")))
run("wii", games / "test-wii.iso", "wiisave", *saves)
print("All tests passed.")
