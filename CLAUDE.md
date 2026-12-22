# Vegas 2 House Rules

## Design document
The canonical design doc for Vegas 2 House Rules is this Claude Doc:
https://claude.ai/artifact/JrUCJYCiDXR598xmqYYoWr

- Access it with the Claude Docs connector, not WebFetch.
- Read the relevant section before starting work on a feature.
- When a feature's status changes or a finding settles an open question,
  update the doc in place. Keep edits small.
- Ask me before changing design decisions or presets.
- Don't keep a second copy of the design in this repo.

## Build
Run `build.bat` from PowerShell (`& .\build.bat`); Git Bash can't run it directly. Output is
`build\dinput8.dll` plus a copy of `HouseRules.ini`. A "'vswhere.exe' is not recognized" line
during the build is harmless.

## Ghidra
- Ghidra 11.4.3 is at `G:\Ghidra\ghidra_11.4.3_PUBLIC`. It needs JDK 21 to compile scripts
  (JDK 25, the system `JAVA_HOME`, can't load them).
- JDK 21 is Eclipse Temurin at `C:\Program Files\Eclipse Adoptium\jdk-21.0.13.10002-hotspot`,
  selected by `JAVA_HOME_OVERRIDE` in `support\launch.properties` (forward slashes in the path).
  If a Temurin update changes the folder name, update that line.
- The analyzed project is `re\ghidra\R6V2.gpr` (program `RainbowSixVegas2_SADS.exe`). Decompile
  functions without modifying it:

  ```
  & "G:\Ghidra\ghidra_11.4.3_PUBLIC\support\analyzeHeadless.bat" re\ghidra R6V2 `
    -process RainbowSixVegas2_SADS.exe -noanalysis -readOnly `
    -scriptPath tools\ghidra -postScript DecompileAt.java <outfile> <hexaddr> [<hexaddr> ...]
  ```

  Run it from the repo root and give `<outfile>` as an absolute path. Addresses are hex without
  `0x` and must be function entry points.
