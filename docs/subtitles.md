# Changing the subtitles

The English subtitles are built into the mod. You can correct lines or translate them with a text file of your own.

## Set up

1. In the folder with `HouseRules.ini` (the game's `Binaries` folder), make a folder called `Subtitles`.
2. In it, make a text file called `English.tsv`, saved as UTF-8. Keep that name for other languages too.
3. Add the lines you want to change, as described below.
4. Restart the game. Do that after every change to the file.

## The lines

Each line of the file is one recording: its name, the speaker and the text, separated by tabs.

```
story/Play_VO_BISH_L0T_T-1_001_03SIX_GRV	Six	Bishop.
```

- **Name:** the first column of [`subtitles/English.tsv`](../subtitles/English.tsv) in this repository has them all,
  with the English text to search for. That file has more columns than yours, so don't copy whole rows.
- **Speaker:** leave it empty to keep the original name, but keep both tabs.
- **Text:** what the subtitle says. A line without text is ignored.

You only need the lines you change. All others keep the built-in text.

## Long captions

A `|` splits a long caption. The parts are shown one after the other:

```
NAME	SPEAKER	The first part of a long line, | and the rest of it.
```

If the English caption is also split, use as many parts as it has: yours then change at exactly the same times.
Otherwise the times are estimated from the length of the text. The English splits are in
[`subtitles/splits.tsv`](../subtitles/splits.tsv), with one row per part.

## If it doesn't work

In `HouseRules.ini`, set `Log=1` under `[Debug]` and restart the game. `HouseRules.log`, in the same folder, then
says how many lines of your file were used.

- **No such message:** the file wasn't found. Check the folder, and that the name isn't really `English.tsv.txt`.
- **Fewer lines than you wrote:** some have spaces instead of tabs, or no text.
- **All lines used, but one doesn't change:** check its recording name.
- **A warning about UTF-16:** save the file as UTF-8.
