"""Split long captions into parts of at most two rows, timed to the voice.

    python tools/caption_splits.py [--audio FOLDER]    rewrite subtitles/splits.tsv, and list the splits

tools/transcripts.py does the same on every save. subtitles/splits.tsv has one row per part: recording,
start (seconds into the recording), text. Recordings whose caption isn't split have none. The mod shows a
line whole if its parts no longer add up to its text in English.tsv.

A | in the reviewed text is a split wanted there. Parts still too long, and long lines without one, are
split where it costs least: after a sentence, else after a comma, else before a word like "and", with a
bonus for a pause in the voice and for parts of similar length. The times are those of the words in the
two transcription models' drafts (drafts_v2.jsonl, drafts_v3.jsonl, drafts_video.jsonl in the audio folder).
"""
import csv, difflib, json, os, re, textwrap

ROW, ROWS = 70, 2  # letters in a row of the caption box (VoiceCaptions.h), and the most rows
JOINERS = set("and but or so because that when while if which who where until before after than to for with "
              "y o pero porque que cuando si para con".split())


def plain(text):
    """The text as shown: without split marks."""
    return " ".join(text.replace("|", " ").split())


def norm(word):
    return re.sub(r"[\W_]", "", word.lower())


def rows(speaker, text):
    return len(textwrap.wrap(speaker + ": " + text, ROW))


def load_words(audio):
    """The words of each recording's drafts, as (first letters' time, last letters' time, word)."""
    found = {}
    for name in ("drafts_v2.jsonl", "drafts_v3.jsonl", "drafts_video.jsonl"):
        path = os.path.join(audio, name)
        if os.path.exists(path):
            with open(path, encoding="utf-8") as h:
                for line in h:
                    d = json.loads(line)
                    found.setdefault(d["file"][len("voices/"):-len(".wav")], []).append((d["tokens"], d["timestamps"]))
    return found


def join_tokens(tokens, times):
    words = []
    for token, t in zip(tokens, times):
        if token[:1] in " \u2581" or not words:
            words.append([t, t, token.strip(" \u2581")])
        else:
            words[-1][2] += token
            if norm(token):
                words[-1][1] = t
    return [w for w in words if norm(w[2])]


def word_times(words, drafts, seconds):
    """(start, end, heard) of each word: from the draft that has the most of them, else estimated."""
    best = []
    for tokens, times in drafts:
        heard = join_tokens(tokens, times)
        found = [None] * len(words)
        a, b = [norm(w) for w in words], [norm(w[2]) for w in heard]
        for i, j, n in difflib.SequenceMatcher(None, a, b, autojunk=False).get_matching_blocks():
            for k in range(n):
                found[i + k] = heard[j + k][:2]
        if not best or sum(map(bool, found)) > sum(map(bool, best)):
            best = found
    best = best or [None] * len(words)
    at = [0]  # letters before each word
    for w in words:
        at.append(at[-1] + len(w) + 1)
    out = []
    for i, f in enumerate(best):
        if f:
            out.append((f[0], f[1], True))
            continue
        before = next((k for k in range(i, -1, -1) if best[k]), None)
        after = next((k for k in range(i, len(words)) if best[k]), None)
        a0, t0 = (at[before], best[before][0]) if before is not None else (0, 0)
        a1, t1 = (at[after], best[after][0]) if after is not None else (at[-1], seconds)
        t = t0 + (max(t1, t0) - t0) * (at[i] - a0) / max(a1 - a0, 1)
        out.append((t, t, False))
    return out


def cut(words, times, speaker):
    """Where the parts of these words start, as word numbers: 0 first."""
    if rows(speaker, " ".join(words)) <= ROWS or len(words) < 2:
        return [0]
    total, best = len(" ".join(words)), None
    for i in range(1, len(words)):
        last, a, b = words[i - 1].rstrip("\"'”’)"), len(" ".join(words[:i])), len(" ".join(words[i:]))
        cost = 0 if last[-1:] in ".?!…" and last else 25 if last[-1:] in ",;:" and last else 45 if norm(words[i]) in JOINERS else 90
        if times[i][2] and times[i - 1][2]:
            cost -= 40 * min(max(times[i][0] - times[i - 1][1] - 0.3, 0), 1)
        cost += 60 * abs(a - b) / total + (30 if min(a, b) < 20 else 0)
        if best is None or cost < best[0]:
            best = cost, i
    i = best[1]
    return cut(words[:i], times[:i], speaker) + [i + k for k in cut(words[i:], times[i:], speaker)]


def split(text, speaker, drafts=(), seconds=0):
    """The parts of a caption as (start in seconds, text), or [] if it stays whole."""
    words, starts = [], [0]
    for piece in text.split("|"):
        if words and piece.split() and starts[-1] != len(words):
            starts.append(len(words))
        words += piece.split()
    if len(starts) == 1 and rows(speaker, " ".join(words)) <= ROWS:
        return []
    times = word_times(words, drafts, seconds)
    cuts = []
    for a, b in zip(starts, starts[1:] + [len(words)]):
        cuts += [a + k for k in cut(words[a:b], times[a:b], speaker)]
    if len(cuts) < 2:
        return []
    out, last = [], 0
    for a, b in zip(cuts, cuts[1:] + [len(words)]):
        last = max(last, times[a][0]) if a else 0
        out.append((last, " ".join(words[a:b])))
    return out


class Splitter:
    def __init__(self, audio, seconds):
        self.words, self.seconds, self.done = load_words(audio), seconds, {}

    def parts(self, recording, speaker, text):
        key = recording, speaker, text
        if key not in self.done:
            self.done[key] = split(text, speaker, self.words.get(recording, ()), self.seconds.get(recording, 0))
        return self.done[key]

    def write(self, path, table):
        """table: the rows of English.tsv, in order."""
        with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as h:
            h.write("recording\tstart\ttext\n")
            for r in table:
                if r["status"] != "wordless":
                    for start, text in self.parts(r["recording"], r["speaker"], r["text"]):
                        h.write("%s\t%.2f\t%s\n" % (r["recording"], start, text))
        os.replace(path + ".tmp", path)


def main():
    import argparse
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--audio", default=r"G:\Vegas2Audio")
    a = p.parse_args()
    folder = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "subtitles")
    with open(os.path.join(folder, "English.tsv"), encoding="utf-8", newline="") as h:
        lines = [l.rstrip("\r").split("\t") for l in h.read().split("\n") if l]
    table = [dict(zip(lines[0], l)) for l in lines[1:]]
    seconds = {}
    for name in ("drafts.csv", "videos.csv"):
        with open(os.path.join(a.audio, name), encoding="utf-8-sig", newline="") as h:
            seconds.update((d["file"][len("voices/"):-len(".wav")], float(d["seconds"])) for d in csv.DictReader(h))
    s = Splitter(a.audio, seconds)
    s.write(os.path.join(folder, "splits.tsv"), table)
    for r in table:
        parts = r["status"] != "wordless" and s.parts(r["recording"], r["speaker"], r["text"])
        if parts:
            print("%s, %.1f s" % (r["recording"], seconds.get(r["recording"], 0)))
            for start, text in parts:
                print("  %5.2f  %s" % (start, text))


if __name__ == "__main__":
    main()
