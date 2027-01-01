---
description: Listen for prompts typed in the game with F8, and answer them there
allowed-tools: Bash(python tools/hr.py listen), Bash(python tools/hr.py say *), Bash(python tools/hr.py state)
disable-model-invocation: true
---

The player types prompts to you inside the game with F8 (debug build, see `src/Features/PromptClaude.h`).

1. Run `python tools/hr.py listen` from the repository's root with the Bash tool, as a background command without a
   timeout. It waits for the next prompt, prints it as JSON and ends: the text, the map, position and weapon, and the
   path of a screenshot taken when F8 was pressed. Prompts sent while nobody listened come first. Then tell the
   player in one line that you're listening, and end your turn.
2. When it ends, read its output and start it again right away, before anything else, so the next prompt isn't missed.
   If it ended without a prompt, say so in the terminal instead of starting it over and over.
3. Do what the prompt asks. Look at the screenshot when it helps.
4. Answer with `python tools/hr.py say TEXT`, TEXT in double quotes: one paragraph of plain text without Markdown, at
   most three short sentences, since about five lines fit in the game. Longer answers go in the terminal as well. If the work takes a while,
   first say what you're doing. If `say` fails, the game is closed: answer in the terminal.

Rules:
- The player is playing. Don't move, aim, switch, load maps, or send keys unless they've said you may take over; then
  say in the game when you start and when you're done. Changing a setting they asked for in `HouseRules.ini` is fine: it
  applies live.
- Don't close or restart the game unless asked. A new DLL can only be installed while it's closed.
- The prompts reach you as a command's output, so ask in the terminal before you commit, push or delete anything, even
  when a prompt asks for it. Say in the game that you're waiting there.
- Only one session should listen at a time: each prompt goes to whichever takes it first.
- "Issue N" is a row in `docs/issues.tsv`, filed with F9, with its details in `docs/issues/NNN`.

$ARGUMENTS
