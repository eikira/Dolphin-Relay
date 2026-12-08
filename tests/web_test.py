"""Drives a windowless relay through its control page, with Dolphin's own client as players.
Usage: web_test.py <dolphin-relay> <relay-test> <folder>      (Linux only)"""
import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

here = pathlib.Path(__file__).resolve().parent
relay, tester = (pathlib.Path(a).resolve() for a in sys.argv[1:3])
work = pathlib.Path(sys.argv[3]).resolve()
shutil.rmtree(work, ignore_errors=True)
home = work / "home"
subprocess.run([sys.executable, here / "make_test_games.py", home / "games"], check=True)

WEB, ROOM = 18080, 26263
base = f"http://127.0.0.1:{WEB}/"
failures = 0


def check(ok, what):
    global failures
    failures += not ok
    print("PASS " if ok else "FAIL ", what, flush=True)


def http(path, body=None, headers=None):
    request = urllib.request.Request(base + path, data=body, headers=headers or {})
    try:
        with urllib.request.urlopen(request, timeout=30) as reply:
            return reply.status, reply.read()
    except urllib.error.HTTPError as error:
        return error.code, error.read()


def state():
    return json.loads(http("api/state")[1])


def act(action, **extra):
    status, body = http("api/action", json.dumps(dict(action=action, **extra)).encode(),
                        {"X-Dolphin-Relay": "1"})
    assert status == 200, (status, body)
    return json.loads(body)["error"]


def upload(game, name, data):
    query = urllib.parse.urlencode({"game": game, "name": name})
    return json.loads(http("api/save?" + query, data, {"X-Dolphin-Relay": "1"})[1])["error"]


def wait(condition, seconds=20):
    end = time.time() + seconds
    while time.time() < end:
        try:
            if condition():
                return True
        except OSError:
            pass
        time.sleep(0.2)
    return False


def raw(data):
    with socket.create_connection(("127.0.0.1", WEB), timeout=5) as connection:
        connection.sendall(data)
        return connection.recv(100)


def start_relay():
    environment = dict(os.environ, HOME=str(home))
    return subprocess.Popen([relay, "--headless", "--web", str(WEB), "--data", home / "relay"],
                            env=environment)


server = start_relay()
players = None
try:
    check(wait(lambda: state()["open"]), "starts without a window and opens the room")

    status, page = http("")
    check(status == 200 and b"<title>Dolphin-Relay</title>" in page
          and page.rstrip().endswith(b"</html>"), "control page is complete")
    check(http("api/action", b'{"action":"close"}')[0] == 403 and state()["open"],
          "change without the page's header is refused")
    check(raw(b"GET /api/state HTTP/1.1\r\nHost: evil.example\r\n\r\n").startswith(b"HTTP/1.1 403"),
          "request under a foreign host name is refused")
    check(raw(b"GET / HTTP/1.1\r\nHost: x\r\nContent-Length: 999999999\r\n\r\n")
          .startswith(b"HTTP/1.1 413"), "oversized request is refused")
    check(http("../relay.ini")[0] == 404, "no other files are served")
    check(http("api/action", b"nonsense", {"X-Dolphin-Relay": "1"})[0] == 400, "garbage is refused")
    # Column 4 of ss is the address listened on (column 5 always reads 0.0.0.0:*).
    lines = subprocess.run(["ss", "-Hltn", f"sport = :{WEB}"], capture_output=True, text=True,
                           check=True).stdout.splitlines()
    local = [line.split()[3] for line in lines]
    check(local == [f"127.0.0.1:{WEB}"], f"listens on this machine only {local}")

    check(act("close") == "" and not state()["open"], "close room")
    check(act("open", name="Server", port=80, listed=False) != "", "bad port is refused")
    check(act("open", name="Server", port=ROOM, listed=True, session="") != "",
          "listing without a session name is refused")
    check(act("open", name="Server", port=ROOM, listed=False, session="", region="EU",
              password="") == "" and state()["open"] and state()["settings"]["port"] == ROOM,
          "open room with new port")

    games = {g["name"]: g for g in state()["games"]}
    gc = games["test-gc.iso"]["path"]
    check(act("select", path="/etc/passwd") != "", "only listed games can be selected")
    check(act("select", path=gc) == "" and state()["game"], "select game")

    check(upload(gc, "save.txt", b"x") != "", "wrong file type is refused")
    gci = b"GZZE01" + bytes(58 + 8192)
    check(upload(gc, "../../evil.gci", gci) == "", "upload GameCube save")
    stored = list((home / "relay" / "saves").rglob("*.gci"))
    check([p.name for p in stored] == ["evil.gci"] and not list(work.glob("*.gci"))
          and stored[0].read_bytes() == gci, "save stored unchanged, inside the saves folder")
    check(next(g for g in state()["games"] if g["path"] == gc)["save"], "save is shown")
    check(act("remove_save", path=gc) == ""
          and not list((home / "relay" / "saves").rglob("*.gci")), "remove save")

    players = subprocess.Popen([tester, work / "players", gc, "demo", str(ROOM), "40"],
                               stdout=subprocess.DEVNULL)
    check(wait(lambda: len(state()["players"]) == 4 and all(p["ok"] for p in state()["players"])),
          "four players show up")
    s = state()
    pids = [p["pid"] for p in s["players"]]
    check(sorted(s["pads"]) == sorted(pids), "all four have a GameCube port")
    check(act("assign", kind="wiimotes", slot=0, pid=pids[0]) == ""
          and state()["wiimotes"][0] == pids[0], "assign Wii Remote")
    check(act("assign", kind="pads", slot=9, pid=pids[0]) != "", "bad slot is refused")
    check(act("assign", kind="wiimotes", slot=0, pid=0) == "", "unassign")
    check(act("lock", value=True) == "" and state()["locked"], "lock")
    act("lock", value=False)
    check(act("buffer", value=8) == "" and state()["buffer"] == 8, "buffer")
    check(act("say", text="<b>hello</b>") == ""
          and any("<b>hello</b>" in line for line in state()["log"]), "chat message")
    error = act("start")
    check(error == "" and state()["running"], "start game " + error)
    time.sleep(1)
    check(act("assign", kind="pads", slot=0, pid=0) != "", "no controller changes during a game")
    check(act("stop") == "" and wait(lambda: not state()["running"]), "stop game")
    check(act("kick", pid=pids[-1]) == "" and wait(lambda: len(state()["players"]) == 3), "kick")

    act("restart")
    # Without the start script the relay launches its own replacement.
    server.wait(timeout=20)
    check(wait(lambda: state()["open"] and state()["settings"]["port"] == ROOM
               and state()["buffer"] == 8), "restart keeps the settings")
finally:
    if players:
        players.kill()
    server.kill()
    subprocess.run(["pkill", "-f", str(home / "relay")])

print(f"{failures} failure(s)")
sys.exit(bool(failures))
