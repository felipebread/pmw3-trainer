# Dear ImGui

Unmodified core and Win32/DX9 backend sources from official tag **v1.92.5**:
https://github.com/ocornut/imgui/tree/v1.92.5

Fetched 2026-11-21 from `raw.githubusercontent.com/ocornut/imgui/v1.92.5/`.
The fifteen downloaded files (including the MIT license) are recorded in
`SHA256SUMS.txt`; CMake checks their exact bytes at configuration. The pinned
files and manifest trigger reconfiguration on incremental builds. Builds do
not download dependencies. Keep these files byte-preserved in Git. Only this
local provenance file, the checksum manifest and `.gitattributes` are added.

P5.0 used ImGui's bundled default font for its proof badge. P5.2 loads Segoe UI
Regular, Bold and Semilight from the Windows Fonts directory for the selected
Metro design. Missing Bold or Semilight uses Regular; missing Regular uses
ImGui's bundled default font. The renderer reports these fallbacks without
faulting. No Segoe UI font file is redistributed here.
