"""Review the drafted voice lines and write the English transcripts.

    python tools/transcripts.py                 open the review page in the browser
    python tools/transcripts.py --no-browser    only start it, and print the address
    python tools/transcripts.py --audio FOLDER  where the extracted audio is (default G:\\Vegas2Audio)

The page (transcripts.html) runs on this PC only. It reads drafts.csv, videos.csv (lines from the
story videos' soundtracks) and the voices folder from the audio folder, and saves every decision straight away to subtitles/English.tsv, one row per
recording: recording, line, status (approved, unsure, wordless or open), speaker, text, note.
Recordings with the same "line" are the same words and were reviewed together. "open" rows were
changed (new text, a note, or split off from their group) but not approved yet. Recordings without
a row haven't been touched. A | in the text splits a long caption there. Every save also rewrites
subtitles/splits.tsv (see caption_splits.py). Close the console window, or press Ctrl+C in it, to stop.
"""
import argparse, collections, csv, difflib, json, os, re, threading, time, webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import caption_splits

HERE = os.path.dirname(os.path.abspath(__file__))
FIELDS = ["recording", "line", "status", "speaker", "text", "note"]
STATUSES = {"approved", "unsure", "wordless", "open"}
CATEGORIES = ["story", "video", "radio", "squad", "player", "enemy", "hostage", "other"]
# Speaker codes in the cue names, and the names captions show: what the other characters call them.
NAMES = {
    "NEG": "Monroe",   # Lieutenant Monroe, the negotiator
    "SGK": "Gary",     # Gary Kenyon, the helicopter pilot
    "TMC": "Miguel",   # Miguel Cabrero
    "NSN": "Neville",  # Scott Neville
    "NAL": "Lawrence",  # Aaron Lawrence, of the NSA
    "CDC": "Cohen",    # Dennis Cohen, at the convention center
    "TAC": "Alvarez",  # Alvarez Cabrero
    "JOE": "Joanna",   # gives her own name in Mission 6
    "DTR": "Terrorist",  # the hostage taker in the prologue; never named
    "COY": "Coyote",   # Miguel's smugglers; the cue names spell out "CoyoteLead"
    "CO2": "Coyote",
    "CL1": "Coyote",
    "HZM": "Hazmat",
    "HZ2": "Hazmat",
    "HH1": "Hostage",
    "HH2": "Hostage",
    "HOS": "Hostage",
    "SSG": "Hostage",  # asks Bishop to save the family in Mission 1
    "SHR": "Echo Team Leader",  # never named
    "NSA": "NSA Agent",  # really Gabriel, but captions must not give that away
}
# Story videos start with their mission's code; the lines in their soundtracks are never sound cues.
VIDEOS = {"PIC": "Prologue", "OVG": "Mission 1", "LVU": "Mission 2", "CVC": "Mission 3", "THE": "Mission 4",
          "DES": "Mission 5", "COS": "Mission 6"}
SAME = 0.75  # drafts at least this alike count as the same words


def norm(s):
    return " ".join(re.sub(r"[^\w' ]", " ", s.lower()).split())


def alike(a, b):
    return difflib.SequenceMatcher(None, norm(a), norm(b)).ratio()


def natural(s):
    return [(1, int(p), "") if p.isdigit() else (0, 0, p.lower()) for p in re.split(r"(\d+)", s) if p]


def tidy(s):
    """A draft as proposed text: shouted capitals become a normal sentence."""
    return s[:1] + s[1:].lower() if s.isupper() and len(s) > 4 else s


def drafts_of(r):
    """A recording's drafts, the more trustworthy first: version 2 knows only English."""
    pair = [r["v3"], r["v2"]] if r["spanish"] else [r["v2"], r["v3"]]
    return [d for d in pair if norm(d)]


def mission_of(name):
    m = re.search(r"_L0(\w)_|_MCRO_M0(\w)_", name)
    if not m:
        return ""
    n = m.group(1) or m.group(2)
    return "Prologue" if n == "T" else "Mission " + n


def load_recordings(audio):
    """Every recording in review order, with its default group and proposed text."""
    recs = []
    for source in ("drafts.csv", "videos.csv"):
        if not os.path.exists(os.path.join(audio, source)):
            continue
        with open(os.path.join(audio, source), encoding="utf-8-sig", newline="") as h:
            drafts = list(csv.DictReader(h))
        for d in drafts:
            key = d["file"][len("voices/"):-len(".wav")]
            name = key.split("/")[-1]
            if not d["speaker"] and "_Harlan_" in name:  # the game's own name for Bishop
                d["speaker"], d["version"] = "Bishop", d["version"] or "male"
            elif not d["speaker"] and name.endswith("MICH"):
                d["speaker"] = "Michael"
            elif not d["speaker"] and name.startswith("VO_Disp_"):  # answers the enemies' calls for backup
                d["speaker"] = "Dispatcher"
            elif not d["speaker"] and name.startswith(("VO_MPB_", "VO_MULT_")):  # multiplayer
                d["speaker"] = "Announcer"
            recs.append(dict(
                key=key, category=d["category"], speaker=NAMES.get(d["speaker"], d["speaker"]), version=d["version"],
                mission=VIDEOS[name[:3]] if d["category"] == "video" else mission_of(name), seconds=float(d["seconds"]), v2=d["draft_v2"], v3=d["second_opinion_v3"],
                spanish="Spanish" in name, maybe_wordless=bool(d["wordless"]), short="little text" in d["flags"],
                line=d["shared_line"], pair=d["pair"], suggested=d.get("suggested", ""), position=len(recs)))
    by_key = {r["key"]: r for r in recs}

    for r in recs:
        if r["line"]:
            continue
        other = by_key.get(r["pair"][len("voices/"):-len(".wav")]) if r["pair"] else None
        if not other and "Harlan_F_" in r["key"]:  # female Bishop's callouts, where she says the same words
            other = by_key.get(r["key"].replace("Harlan_F_", "Harlan_"))
            if other and max([alike(a, b) for a in drafts_of(r) for b in drafts_of(other)] or [0]) < SAME:
                other = None
        # Male Bishop's recording, or a squad line's first take, names the pair.
        r["line"] = min(r["key"], other["key"], key=lambda k: ("Harlan_F_" in k, len(k), k)) if other else r["key"]

    groups = collections.OrderedDict()
    for r in recs:
        groups.setdefault(r["line"], []).append(r)
    for members in groups.values():
        every = [d for r in members for d in drafts_of(r)]
        # The draft most like all the others; between equals, one that isn't in capitals.
        best = max(every, key=lambda a: (round(sum(alike(a, b) for b in every), 3), not a.isupper()), default="") \
            if len(members) > 1 else next(iter(every), "")
        for r in members:
            own = drafts_of(r)
            r["proposed"] = r["suggested"] or tidy(best)
            r["own"] = r["suggested"] or (tidy(own[0]) if own else "")
            r["odd"] = len(members) > 1 and max([alike(best, d) for d in own] or [0]) < SAME

    def order(members):
        r = members[0]
        if r["category"] == "video":  # listed in the order they play
            return CATEGORIES.index("video"), [(1, r["position"], "")]
        name = r["key"].split("/")[-1]
        scene = re.sub(r"^(Play_)?VO_", "", name).replace("L0T", "L00").replace("M0T", "M00").replace("_T-", "_0-").replace("_T_", "_0-")
        return CATEGORIES.index(r["category"]), natural(scene)

    out = []
    for members in sorted(groups.values(), key=order):
        for r in members:
            del r["pair"], r["suggested"], r["position"]
            out.append(r)
    return out


class Transcripts:
    """The saved rows. The file is read again before each write, so edits made elsewhere survive."""

    def __init__(self, path, recordings, splitter):
        self.splitter, self.splits = splitter, os.path.join(os.path.dirname(path), "splits.tsv")
        self.path, self.lock = path, threading.Lock()
        self.order = {r["key"]: i for i, r in enumerate(recordings)}
        self.speakers = {r["key"]: r["speaker"] for r in recordings}

    def update_speakers(self):
        """Bring rows saved before a speaker was named up to date."""
        if any(row["speaker"] != self.speakers.get(k, row["speaker"]) for k, row in self.read().items()):
            self.save([])

    def read(self):
        if not os.path.exists(self.path):
            return {}
        with open(self.path, encoding="utf-8", newline="") as h:
            lines = h.read().replace("\r\n", "\n").split("\n")
        if lines[0].split("\t") != FIELDS:
            raise ValueError("%s doesn't start with the expected column names" % self.path)
        rows = {}
        for n, line in enumerate(lines[1:], 2):
            if line:
                cells = line.split("\t")
                if len(cells) != len(FIELDS):
                    raise ValueError("%s, line %d: expected %d columns" % (self.path, n, len(FIELDS)))
                rows[cells[0]] = dict(zip(FIELDS, cells))
        return rows

    def save(self, changes):
        """Write the changed rows; one without a status is removed."""
        for c in changes:
            if c["recording"] not in self.order or c.get("status") and c["status"] not in STATUSES:
                raise ValueError("unknown recording or status: %r" % c)
        with self.lock:
            rows = self.read()
            for c in changes:
                if c.get("status"):
                    rows[c["recording"]] = {f: " ".join(str(c.get(f, "")).split()) for f in FIELDS}
                else:
                    rows.pop(c["recording"], None)
            for k, row in rows.items():
                row["speaker"] = self.speakers.get(k, row["speaker"])
            os.makedirs(os.path.dirname(self.path), exist_ok=True)
            with open(self.path + ".tmp", "w", encoding="utf-8", newline="\n") as h:
                h.write("\t".join(FIELDS) + "\n")
                for k in sorted(rows, key=lambda k: (self.order.get(k, len(self.order)), k)):
                    h.write("\t".join(rows[k][f] for f in FIELDS) + "\n")
            for wait in (0.1, 0.3, 1, None):  # an antivirus or editor can hold the file for a moment
                try:
                    os.replace(self.path + ".tmp", self.path)
                    break
                except PermissionError:
                    if wait is None:
                        raise
                    time.sleep(wait)
            self.write_splits([rows[k] for k in sorted(rows, key=lambda k: (self.order.get(k, len(self.order)), k))])

    def write_splits(self, table):
        """The review is saved by now, so a failure here isn't one of the save: the next save repairs it."""
        try:
            self.splitter.write(self.splits, table)
        except OSError as e:
            print("Couldn't write %s: %s" % (self.splits, e), flush=True)


def handler(audio, recordings, transcripts, port):
    known = {r["key"] for r in recordings}
    hosts = {"127.0.0.1:%d" % port, "localhost:%d" % port}

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *args):
            pass

        def reply(self, code, kind, body, extra=()):
            self.send_response(code)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            for k, v in extra:
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(body)

        def fail(self, code, text):
            self.close_connection = True
            self.reply(code, "text/plain; charset=utf-8", text.encode("utf-8"))

        def local(self):
            """Only this page may talk to the tool, not another website open in the browser."""
            origin = self.headers.get("Origin")
            return self.headers.get("Host") in hosts and (not origin or origin.split("//")[-1] in hosts)

        def do_GET(self):
            if not self.local():
                return self.fail(403, "not allowed")
            if self.path == "/":
                with open(os.path.join(HERE, "transcripts.html"), "rb") as h:
                    return self.reply(200, "text/html; charset=utf-8", h.read(), [("Cache-Control", "no-store")])
            if self.path == "/data":
                try:
                    rows = list(transcripts.read().values())
                except (OSError, ValueError) as e:
                    return self.fail(500, str(e))
                body = json.dumps({"recordings": recordings, "rows": rows}).encode("utf-8")
                return self.reply(200, "application/json", body, [("Cache-Control", "no-store")])
            if self.path.startswith("/audio/") and self.path[7:] in known:
                return self.sound(os.path.join(audio, "voices", self.path[7:] + ".wav"))
            self.fail(404, "not found")

        def sound(self, path):
            try:
                with open(path, "rb") as h:
                    data = h.read()
            except OSError as e:
                return self.fail(404, str(e))
            m = re.match(r"bytes=(\d+)-(\d*)$", self.headers.get("Range", ""))
            extra = [("Accept-Ranges", "bytes"), ("Cache-Control", "max-age=3600")]
            if not m or int(m.group(1)) >= len(data):
                return self.reply(200, "audio/wav", data, extra)
            first, last = int(m.group(1)), min(int(m.group(2) or len(data) - 1), len(data) - 1)
            extra.append(("Content-Range", "bytes %d-%d/%d" % (first, last, len(data))))
            self.reply(206, "audio/wav", data[first:last + 1], extra)

        def do_POST(self):
            if not self.local() or self.path not in ("/save", "/split") or self.headers.get("Content-Type") != "application/json":
                return self.fail(403, "not allowed")
            try:
                body = json.loads(self.rfile.read(int(self.headers["Content-Length"])).decode("utf-8"))
                if self.path == "/split":  # how a text would be shown
                    parts = caption_splits.split(body["text"], body["speaker"], transcripts.splitter.words.get(body["recording"], ()),
                                                 transcripts.splitter.seconds.get(body["recording"], 0))
                    return self.reply(200, "application/json", json.dumps(parts).encode("utf-8"))
                transcripts.save(body)
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as e:
                return self.fail(500, str(e))
            self.reply(200, "application/json", b"{}")

    return Handler


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--audio", default=r"G:\Vegas2Audio")
    p.add_argument("--out", default=os.path.join(os.path.dirname(HERE), "subtitles", "English.tsv"))
    p.add_argument("--port", type=int, default=8765)
    p.add_argument("--no-browser", action="store_true")
    a = p.parse_args()
    if not os.path.exists(os.path.join(a.audio, "drafts.csv")):
        p.exit(1, "No drafts.csv in %s. Give the audio folder with --audio.\n" % a.audio)
    url = "http://127.0.0.1:%d/" % a.port
    # Windows lets two servers share a port unless this is off; a second copy must fail instead.
    ThreadingHTTPServer.allow_reuse_address = False
    ThreadingHTTPServer.daemon_threads = True
    try:
        server = ThreadingHTTPServer(("127.0.0.1", a.port), BaseHTTPRequestHandler)
    except OSError:
        p.exit(1, "Port %d is in use; the review page may already be running at %s\n" % (a.port, url))
    print("Reading the drafts...", flush=True)
    recordings = load_recordings(a.audio)
    splitter = caption_splits.Splitter(a.audio, {r["key"]: r["seconds"] for r in recordings})
    transcripts = Transcripts(os.path.abspath(a.out), recordings, splitter)
    try:
        transcripts.update_speakers()
    except (OSError, ValueError) as e:
        p.exit(1, "%s\n" % e)
    server.RequestHandlerClass = handler(a.audio, recordings, transcripts, a.port)
    print("Review page: %s\nSaving to:   %s\nPress Ctrl+C to stop." % (url, transcripts.path), flush=True)
    if not a.no_browser:
        webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
