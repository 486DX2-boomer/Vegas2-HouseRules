"""Drive a debug build of the mod (build.bat debug) through its command pipe.

    python tools/hr.py help                     every command the running game accepts
    python tools/hr.py state                    map, location, rotation, weapon, ammo
    python tools/hr.py teleport 100 200 300 0 90
    python tools/hr.py screenshot nohud
    python tools/hr.py launch 03_Convention_03  start the game straight into a map and wait for it
    python tools/hr.py open 03_Convention_03a   travel in a running game (doesn't wait)
    python tools/hr.py wait [MAP]               wait until MAP (or any map) is loaded with a pawn
    python tools/hr.py maps [FILTER]            map names, from the game's files

Each command prints the game's JSON reply; the exit code is 1 if it failed. Single player only.
"""
import glob, json, os, re, subprocess, sys, time

PIPE = r"\\.\pipe\HouseRules"
EXE = "R6Vegas2_Game.exe"


def game_dir():
    """The game folder, found through Steam's library list."""
    import winreg
    with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as k:
        steam = winreg.QueryValueEx(k, "SteamPath")[0]
    libraries = [steam]
    vdf = os.path.join(steam, "steamapps", "libraryfolders.vdf")
    if os.path.exists(vdf):
        libraries += [p.replace("\\\\", "\\") for p in re.findall(r'"path"\s+"(.+?)"', open(vdf, encoding="utf-8").read())]
    for lib in libraries:
        d = os.path.join(lib, "steamapps", "common", "Rainbow Six Vegas 2")
        if os.path.isdir(d):
            return d
    sys.exit("can't find the game folder through Steam")


def send(line, timeout=0):
    """Sends one command and returns the reply as a dict. With timeout, waits that many seconds
    for the game to open the pipe."""
    deadline = time.time() + timeout
    while True:
        try:
            with open(PIPE, "r+b", buffering=0) as pipe:
                pipe.write((line + "\n").encode())
                reply = b""
                while not reply.endswith(b"\n"):
                    chunk = pipe.read(65536)
                    if not chunk:
                        break
                    reply += chunk
                return json.loads(reply.decode(errors="replace"))
        except (FileNotFoundError, OSError) as e:
            if time.time() >= deadline:
                return {"ok": False, "error": "the game isn't running with a debug build of the mod (%s)" % e}
            time.sleep(0.02)


def running():
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq " + EXE], capture_output=True, text=True).stdout
    return EXE.lower() in out.lower()


def wait(map_name=None, timeout=180):
    """Polls `state` until a pawn exists in map_name (or in any map but the main menu)."""
    deadline = time.time() + timeout
    state = {"ok": False, "error": "timed out"}
    while time.time() < deadline:
        state = send("state", timeout=max(1, deadline - time.time()))
        if state.get("ok") and state.get("pawn"):
            loaded = state.get("map", "")
            if (map_name and loaded.lower() == map_name.split("?")[0].lower()) or \
               (not map_name and not loaded.startswith("PEC_HQ")):
                return state
        time.sleep(1)
    state = dict(state, ok=False, error="timed out waiting for %s" % (map_name or "a map"))
    return state


def maps(pattern=""):
    root = os.path.join(game_dir(), "KellerGame", "CookedPC")
    names = sorted({os.path.splitext(os.path.basename(p))[0] for p in glob.glob(os.path.join(root, "**", "*.rmpc"), recursive=True)})
    return [n for n in names if pattern.lower() in n.lower()]


def launch(url=None, timeout=240):
    if running():
        return {"ok": False, "error": "the game is already running; use `open MAP` to travel"}
    binaries = os.path.join(game_dir(), "Binaries")
    args = [os.path.join(binaries, EXE)] + ([url] if url else [])
    subprocess.Popen(args, cwd=binaries)
    if not url:
        return send("state", timeout=timeout)
    return wait(url, timeout)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    cmd, rest = sys.argv[1], sys.argv[2:]
    if cmd == "launch":
        reply = launch(rest[0] if rest else None)
    elif cmd == "wait":
        reply = wait(rest[0] if rest else None)
    elif cmd == "maps":
        reply = {"ok": True, "maps": maps(rest[0] if rest else "")}
    else:
        reply = send(" ".join([cmd] + rest))
    print(json.dumps(reply, indent=1))
    sys.exit(0 if reply.get("ok") else 1)


if __name__ == "__main__":
    main()
