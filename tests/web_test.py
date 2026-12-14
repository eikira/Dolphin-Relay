"""Drives a windowless relay through its control page, with Dolphin's own client as players.
Usage: web_test.py <dolphin-relay> <relay-test> <folder>      (Linux only)"""
import base64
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
subprocess.run([sys.executable, here / "make_test_games.py", home / "Files"], check=True)

WEB, ROOM = 18080, 26263
base = f"http://127.0.0.1:{WEB}/"
failures = 0


def check(ok, what):
    global failures
    failures += not ok
    print("PASS " if ok else "FAIL ", what, flush=True)


ADMIN = ("Boss", "admin-password-123")
FRIEND = ("ben", "friend-password-123")


def basic(user):
    return {"Authorization": "Basic " + base64.b64encode(":".join(user).encode()).decode()}


def http(path, body=None, headers=None, user=ADMIN, address=None):
    headers = dict(headers or {}, **(basic(user) if user else {}))
    if address:
        headers["X-Forwarded-For"] = address
    request = urllib.request.Request(base + path, data=body, headers=headers)
    try:
        with urllib.request.urlopen(request, timeout=30) as reply:
            return reply.status, reply.read()
    except urllib.error.HTTPError as error:
        return error.code, error.read()


def state(user=ADMIN):
    return json.loads(http("api/state", user=user)[1])


def act_reply(action, user=ADMIN, **extra):
    status, body = http("api/action", json.dumps(dict(action=action, **extra)).encode(),
                        {"X-Dolphin-Relay": "1"}, user=user)
    assert status == 200, (status, body)
    return json.loads(body)


def act(action, user=ADMIN, **extra):
    return act_reply(action, user=user, **extra)["error"]


def upload_file(name, data, user=ADMIN):
    query = urllib.parse.urlencode({"name": name})
    return json.loads(http("api/file?" + query, data, {"X-Dolphin-Relay": "1"}, user=user)[1])["error"]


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


subprocess.run([relay, "--set-admin", ADMIN[0], "--data", home / "relay"], input=ADMIN[1] + "\n",
               text=True, check=True, env=dict(os.environ, HOME=str(home)))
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

    # --- logins
    check(http("", user=None)[0] == 401 and http("api/state", user=None)[0] == 401,
          "nothing without a login")
    check(http("api/action", b'{"action":"close"}', {"X-Dolphin-Relay": "1"}, user=None)[0] == 401
          and state()["open"], "no actions without a login")
    check(raw(f"POST /api/save HTTP/1.1\r\nHost: 127.0.0.1:{WEB}\r\nX-Dolphin-Relay: 1\r\n"
              "Content-Length: 9000000\r\n\r\n".encode()).startswith(b"HTTP/1.1 401"),
          "a stranger's upload is refused before it is received")
    users_file = home / "relay" / "web-users.json"
    check(ADMIN[1] not in users_file.read_text() and users_file.stat().st_mode & 0o077 == 0,
          "password not stored readable, file private")
    check(state()["admin"] and state()["me"] == "Boss", "administrator logs in")
    logout_codes = [http("api/logout", b"", {"X-Dolphin-Relay": "1"}, user=("logout", "logout"))[0]
                    for _ in range(7)]
    check(logout_codes == [401] * 7 and state()["me"] == "Boss",
          "logout returns 401 without triggering IP lockout")
    check(http("api/state", user=("boss", ADMIN[1]))[0] == 200, "user name ignores upper case")
    check(act("user_add", name=FRIEND[0], password="short") != "", "short password is refused")
    check(act("user_add", name="bad name!", password=FRIEND[1]) != "", "odd user name is refused")
    check(act("user_add", name="boss", password=FRIEND[1]) != "",
          "adding a user cannot overwrite the administrator")
    check(act("user_add", name=FRIEND[0], password=FRIEND[1]) == ""
          and state()["users"] == ["ben"], "add a user")
    friend = state(FRIEND)
    check(not friend["admin"] and friend["users"] == [], "user sees no user list")
    check(act("user_add", FRIEND, name="eve", password="x" * 12) != ""
          and act("user_remove", FRIEND, name="boss") != "" and state()["users"] == ["ben"],
          "user cannot manage users")
    check(act("user_remove", name="Boss") != "", "administrator cannot be removed")
    check(act("lock", FRIEND, value=True) == "" and state()["locked"], "user can control the room")
    act("lock", value=False)

    # --- self-service password change
    check(act("change_password", FRIEND, old_password="wrong-password", new_password="new-friend-password-123") != "",
          "wrong current password is refused")
    check(act("change_password", FRIEND, old_password=FRIEND[1], new_password="short") != "",
          "short new password is refused")
    new_friend = (FRIEND[0], "new-friend-password-123")
    check(act("change_password", FRIEND, old_password=FRIEND[1], new_password=new_friend[1]) == "",
          "user can change own password")
    check(http("api/state", user=FRIEND)[0] == 401 and http("api/state", user=new_friend)[0] == 200,
          "new password works immediately and old password is rejected")
    check(act("change_password", new_friend, old_password=new_friend[1], new_password=FRIEND[1]) == "",
          "user can change password back")

    statuses = [http("api/state", user=("ben", "wrong-password-1"), address="203.0.113.9")[0]
                for _ in range(6)]
    check(statuses == [401] * 5 + [429], f"locked out after five wrong passwords {statuses}")
    check(http("api/state", user=FRIEND, address="203.0.113.9")[0] == 429,
          "locked address stays locked")
    check(http("api/state", user=FRIEND, address="198.51.100.4")[0] == 200
          and http("api/state")[0] == 200, "others are not affected")
    check(http("api/state", user=FRIEND, address="198.51.100.4, 203.0.113.9")[0] == 429,
          "a made-up address in front does not help")

    check(act("auto_buffer") != "", "auto buffer needs players with a controller")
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

    # --- files upload, 6h download link without login, active links list, speed cap, and delete
    payload = b"hello dolphin relay file\n" * 100
    check(upload_file("../notes.txt", payload) == "", "upload arbitrary file")
    notes = next((f for f in state()["files"] if f["name"] == "notes.txt"), None)
    check(notes is not None and not notes["is_game"], "non-game file is listed")
    link = act_reply("create_link", FRIEND, path=notes["path"])
    check(link["error"] == "" and link.get("url", "").startswith("/download?token="),
          "user can create download link")
    active = state().get("links", [])
    check(len(active) == 1 and active[0]["name"] == "notes.txt" and active[0]["expires_in"] > 0,
          "active link is listed in state")
    dl_status, dl_body = http(link["url"].lstrip("/"), user=None)
    check(dl_status == 200 and dl_body == payload, "download link works without portal login")
    check(act("delete_link", FRIEND, token=active[0]["token"]) == ""
          and state().get("links") == [] and (home / "Files" / "notes.txt").exists(),
          "manual delete revokes link without deleting file")
    check(http(link["url"].lstrip("/"), user=None)[0] == 404, "revoked download link is refused")

    link2 = act_reply("create_link", FRIEND, path=notes["path"])
    check(link2["error"] == "" and len(state().get("links", [])) == 1, "recreate download link")
    check(act("download_speed", value=5) == "" and state()["download_mbps"] == 5,
          "set download speed limit")
    check(act("download_speed", value=99) == "" and state()["download_mbps"] == 10,
          "download speed limit cannot exceed 10 MB/s")
    check(act("download_speed", value=0) == "" and state()["download_mbps"] == 1,
          "download speed limit cannot go below 1 MB/s")
    check(act("download_speed", value=10) == "" and state()["download_mbps"] == 10,
          "restore 10 MB/s download speed limit")
    check(http("download?token=invalid", user=None)[0] == 404, "invalid download token is refused")
    check(act("delete_file", path=notes["path"]) == ""
          and not (home / "Files" / "notes.txt").exists() and state().get("links") == [],
          "delete file removes file and active links")
    check(http(link2["url"].lstrip("/"), user=None)[0] == 404,
          "deleted file link is no longer valid")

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
    check(act("auto_buffer") == "" and 2 <= state()["buffer"] <= 6, "auto buffer")
    check(act("buffer", value=8) == "" and state()["buffer"] == 8, "buffer")
    check(act("say", text="<b>hello</b>") == ""
          and any("<b>hello</b>" in line for line in state()["log"]), "chat message")
    error = act("start")
    check(error == "" and state()["running"], "start game " + error)
    time.sleep(1)
    check(act("assign", kind="pads", slot=0, pid=0) != "", "no controller changes during a game")
    check(act("stop", FRIEND) == "" and wait(lambda: not state()["running"]), "user stops game")
    check(any("ben stopped the game" in line for line in state()["log"]), "log says who did it")
    check(act("kick", pid=pids[-1]) == "" and wait(lambda: len(state()["players"]) == 3), "kick")

    act("restart")
    # Without the start script the relay launches its own replacement.
    server.wait(timeout=20)
    check(wait(lambda: state()["open"] and state()["settings"]["port"] == ROOM
               and state()["buffer"] == 8), "restart keeps the settings")
    check(http("api/state", user=FRIEND)[0] == 200, "users are kept over a restart")
    check(act("user_remove", name="ben") == "" and http("api/state", user=FRIEND)[0] == 401,
          "removed user is out immediately")
finally:
    if players:
        players.kill()
    server.kill()
    subprocess.run(["pkill", "-f", str(home / "relay")])

print(f"{failures} failure(s)")
sys.exit(bool(failures))
