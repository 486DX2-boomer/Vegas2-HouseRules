"""Run one rpc export of a Frida script against the running game, print the result, detach.

    python tools/frida/fr.py tools/frida/ue3.js find laser
    python tools/frida/fr.py tools/frida/ue3.js dump 0x8e4e700 64

Arguments are parsed as JSON where possible; 0x... addresses stay strings.
Single player only: never attach while connected to a PunkBuster server.
"""
import frida, json, sys

PROCESS = "R6Vegas2_Game.exe"


def arg(a):
    if a.startswith("0x"):
        return a
    try:
        return json.loads(a)
    except ValueError:
        return a


def run():
    script_path, fn, *rest = sys.argv[1:]
    session = frida.attach(PROCESS)
    try:
        script = session.create_script(open(script_path, encoding="utf-8").read())
        script.on("message", lambda m, d: print("MSG", m, file=sys.stderr))
        script.load()
        res = getattr(script.exports_sync, fn)(*[arg(a) for a in rest])
        print(res if isinstance(res, str) else json.dumps(res, indent=1))
    finally:
        session.detach()


def main():
    try:
        run()
    finally:
        frida.shutdown()  # otherwise its unpacked helpers (52 MB) stay in the temp folder after every run


if __name__ == "__main__":
    main()
