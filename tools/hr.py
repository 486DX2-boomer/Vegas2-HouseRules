"""Drive a debug build of the mod (build.bat debug) through its command pipe.

    python tools/hr.py help                     every command the running game accepts
    python tools/hr.py state                    map, location, rotation, weapon, ammo
    python tools/hr.py teleport 100 200 300 0 90
    python tools/hr.py screenshot nohud
    python tools/hr.py launch 03_Convention_03  start the game straight into a map and wait for it
    python tools/hr.py open 03_Convention_03a   travel in a running game (doesn't wait)
    python tools/hr.py wait [MAP]               wait until MAP (or any map) is loaded with a pawn
    python tools/hr.py maps [FILTER]            map names, from the game's files
    python tools/hr.py mark NOTE                save where the player is to docs/locations.tsv
    python tools/hr.py listen                   wait for the next prompt the player types with F8
    python tools/hr.py say TEXT                 answer it in the game

Each command prints the game's JSON reply; the exit code is 1 if it failed. Single player only.
"""
import glob, json, os, re, subprocess, sys, time

PIPE = r"\\.\pipe\HouseRules"
EXE = "R6Vegas2_Game.exe"
LOCATIONS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "docs", "locations.tsv")
PROMPTS = os.path.join(os.path.dirname(LOCATIONS), "prompts")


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


def mark(note):
    """Adds the player's map, location and view to LOCATIONS, to find the place of an issue again."""
    state = send("state")
    if not state.get("ok"):
        return state
    if not state.get("map") or "location" not in state or "rotation" not in state:
        return dict(state, ok=False, error="no player in a map right now; nothing saved")
    x, y, z = ("%.1f" % v for v in state["location"])
    pitch, yaw = ("%.1f" % v for v in state["rotation"][:2])
    row = [time.strftime("%Y-%m-%d %H:%M:%S"), state["map"], x, y, z, pitch, yaw, state.get("weapon", ""),
           " ".join(note.split())]
    new = not os.path.exists(LOCATIONS)
    with open(LOCATIONS, "a", encoding="utf-8", newline="\n") as f:
        if new:
            f.write("time\tmap\tx\ty\tz\tpitch\tyaw\tweapon\tnote\n")
        f.write("\t".join(row) + "\n")
    return {"ok": True, "saved": row, "file": LOCATIONS, "return": "teleport " + " ".join([x, y, z, pitch, yaw])}


def listen():
    """Waits for a prompt that wasn't taken yet, oldest first, marks it as taken and returns it. See PromptClaude.h."""
    os.makedirs(PROMPTS, exist_ok=True)
    listening = os.path.join(PROMPTS, "listening")
    try:
        while True:
            for path in sorted(glob.glob(os.path.join(PROMPTS, "*.json"))):
                taken = path[:-len("json")] + "taken"
                if not os.path.exists(taken):
                    with open(path, encoding="utf-8", errors="replace") as f:
                        prompt = json.load(f)
                    open(taken, "w").close()
                    return dict(prompt, ok=True)
            with open(listening, "w"):
                pass
            time.sleep(1)
    finally:
        if os.path.exists(listening):
            os.remove(listening)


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
    elif cmd == "listen":
        reply = listen()
    elif cmd == "mark":
        reply = mark(" ".join(rest))
    else:
        reply = send(" ".join([cmd] + rest))
    print(json.dumps(reply, indent=1))
    sys.exit(0 if reply.get("ok") else 1)


if __name__ == "__main__":
    main()
