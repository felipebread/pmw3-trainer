<div align="center">

<h1>pmw3-trainer</h1>

<p><strong>Gameplay tweaks for Pac-Man's last <sup><sub>(as of December 2026)</sub></sup> 3D adventure</strong><br>


<p>Current build <code>Version 1.0</code></p>

<p>
<a href="#usage">Usage</a> · 
<a href="#features">Features</a> · 
<a href="#controls">Controls</a> · 
<a href="#troubleshooting-and-uninstalling">Troubleshooting</a> · 
<a href="CHANGELOGS.md">Changelog</a> · 
<a href="LICENSE">Public domain</a>
</p>

</div>

---

## Usage

**0.** You need your own copy of **Pac-Man World 3** for PC (32-bit executable). The trainer checks `PMA_W32_M.exe` before connecting. Only the builds listed below are compatible.

<details>
<summary>Check your copy of the game</summary>

Open PowerShell in the game folder and run this command.

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath .\PMA_W32_M.exe
```
Version | Hash |
| --- | --- |
| RELOADED PAL NoCD | 4dda14f6f4269b55e755c8debf252ee6703167408959abc264bbed1fbb4114a9 |

The hash can appear in uppercase or lowercase.

</details>

**1.** Look for the trainer ZIP under [Releases](https://github.com/felipebread/pmw3-trainer/releases). Extract `pmw3-trainer.exe` and `pmw3-trainer.Runtime.dll` from the same ZIP into one folder. If you have the source code, see **Build from source** below.

**2.** Start **Pac-Man World 3** and wait for the game window to appear. Double click the exectuable or open PowerShell in the trainer folder and run `.\pmw3-trainer.exe`.

**3.** (In Powershell) When the launcher reports `Attachment: Ready`, return to the game and press **Insert**. Click a category to open its panel. Hover over a control for details.

Running the launcher again reconnects to the same game and keeps your current settings. Each new game session starts with effects and locks off.

<details>
<summary>Build from source</summary>

Install CMake 4.2 or newer, Visual Studio 2026 with the MSVC x86 tools and a Windows SDK. Run these commands in PowerShell from the repository root.

```powershell
cmake --preset win32
cmake --build --preset win32-release
.\build\win32\bin\Release\pmw3-trainer.exe --local-check
```

The launcher and runtime DLL appear in `build\win32\bin\Release`. The last command checks that they work together without starting the game.

</details>

## Features

- **Pac-Man** ; Set or lock HP and lives, or turn on **Disable Damage**.
- **Power-ups** ; Choose Ghost Pellet, Chrome, Slowdown (beta), Loop, Super Stomp or Shock and press **Give**. Turn on **Infinite Power-up Duration** to keep a power-up active.
- **Physics** ; Adjust **Super Speed** and **Super Jump** independently.
- **Abilities** ; Use **Infinite Bouncing**, **Super Bounce**, **Always Strongest Bounce**, **Instant Rev Roll Charging** and **Infinite Rev Roll Time**.
- **Game** ; Choose a destination, then press **Load level**. The list includes story levels, maze games, Toc-Man Battle and Erwin’s Lab Cutscene.

Speed, jump and bounce each have a multiplier from **0.1× to 10×**, with **1.5×** as the default. To try **Super Jump** at 2×, open **Physics**, enter `2` in **Jump multiplier** and press **Apply**. Switch on **Super Jump** to use the new value.

## Controls

| Action | Control |
| --- | --- |
| Show or hide the menu | **Insert** by default |
| Next / previous category | **Ctrl+Tab** / **Ctrl+Shift+Tab** |
| Next / previous control | **Tab** / **Shift+Tab** |
| Activate the focused control | **Enter** |
| Close a selector, Appearance, the panel or the menu | **Esc**, one step at a time |
| Change HP, lives or a multiplier | Enter a value and press **Apply**. Use a period for decimals. |
| Keep HP or lives at a value | Enter the value and switch on **Lock HP** or **Lock lives**. |
| Change the theme, accent, menu size or shortcut | Open **Appearance** with the gear beside **Reset**. |

The trainer remembers your theme, accent, menu size, shortcut and multipliers. Choose a shortcut you do not use for gameplay. The trainer reserves that key while the game has focus, even with the menu hidden.

**Reset** turns off effects and locks and saves all three multipliers at 1.5×. It keeps your appearance settings and shortcut. It does not undo HP or lives changes or cancel a level change already in progress.

<details>
<summary>Launcher commands</summary>

Open PowerShell in the trainer folder. Run `.\pmw3-trainer.exe --help` for the full list of commands, including individual features.

| Option | What it does |
| --- | --- |
| `--status` | Check an existing session without loading the runtime. |
| `--list` | Show running copies of the game and their process IDs. |
| `--pid NUMBER` | Connect to the game with that process ID. |
| `--wait` | Wait for the game to start or finish initializing. |
| `--watch` | Stay connected until the game exits, then connect to the next session. |
| `--timeout-sec N` | Limit how long the launcher waits or watches, in seconds. |
| `--list-levels` | Show destination names and IDs. |
| `--diagnostics PATH` | Save a status report and recent log entries to a new file. |
| `--local-check` | Test the launcher and runtime together without the game. |

</details>

## Troubleshooting and uninstalling

- **The menu stays hidden.** Check your saved shortcut and run `.\pmw3-trainer.exe --status`. Once the game starts drawing frames, the renderer should say `ready`.
- **A switch says `Arm`.** The trainer has your request and can apply it when gameplay resumes. Switch it off to prevent it from resuming.
- **An action shows `Unconfirmed`.** Check the game before trying again. The power-up or level change may already have taken effect.
- **Graphics or mod conflicts.** Use the game’s standard Direct3D 9 renderer. Mods that change the same game code can prevent attachment. DXVK 2.7.1 x86 passed limited checks at 640×480. The game failed to start in tests with dxwrapper 1.9.8700.25.
- **The game stays open in the background.** This can happen if you close the window during a movie. Let playback finish before quitting.
- **An antivirus flags a file.** Stop and leave protection enabled. Report the detection name, filename, trainer version and when the alert appeared.

<details>
<summary>Launcher errors and diagnostic reports</summary>

| Message | What to do |
| --- | --- |
| `NoProcess` or `ProcessExited` | Start the game and check `--list`. |
| `SelectionRequired` | Choose the game by its path and start time, or use `--pid NUMBER`. |
| `NotReadyYet` or `NotAttached` | Wait for the game window, then run the launcher again. |
| `WrongExecutable`, `WrongArchitecture`, `WrongHash` or `WrongImage` | Check the game executable against the [supported build](#usage). |
| `AccessDenied` | Run the game and launcher at the same privilege level. |
| `RuntimeFileInvalid` or `IncompatibleRuntime` | Close the game, extract the matching EXE and DLL together, then restart the game. |
| `ConflictingModification` or `ConflictingModule` | Restart the game without the patch or module named in the report. |
| `BootstrapBusy` or `BootstrapPending` | Wait for the first launcher to finish, then check `--status`. |
| `BootstrapFailed` or `RuntimeFaulted` | Save the error details, address the reported problem and restart the game. |
| `EndpointFailed` or `RestartRequired` | Save a report and restart the game. |

To save a report, open PowerShell in the trainer folder and choose an unused filename.

```powershell
.\pmw3-trainer.exe --diagnostics ".\trainer-diagnostics.txt"
```

Check the **Status** line for the connection result. Only `Ready` confirms a connection.

**Review the report before sharing it.** Paths can reveal your Windows username. Remove any private details from the copy you share, including process IDs and log entries from earlier sessions.

</details>

To restore the default preferences, close the game and launcher. Rename `%LOCALAPPDATA%\pmw3-trainer\settings.v1` to an unused backup name. If settings fail to save, check `logs\runtime.log` in the same folder.

To uninstall, close the game and launcher and remove the extracted trainer files. You can also remove `%LOCALAPPDATA%\pmw3-trainer` if you no longer need your preferences or logs.

## License

[Public domain](LICENSE)

Pac-Man World 3 and its assets belong to their respective owners. This unofficial trainer includes no game files.

[MinHook](third_party/minhook/LICENSE.txt) and [Dear ImGui](third_party/imgui/LICENSE.txt) retain their own licenses. The release includes `THIRD-PARTY-NOTICES.txt` with library and font credits.

### AI Disclaimer

<sup><sub>Reported Engagement with AI Level</sub></sup>

*REAL 4: AI models were an active collaborator in the making of this project,*
*generating a major portion of the core content, code and data processing.*

## Credits

Thanks to the creators whose research and mods helped with this project.

- [Pac-Modder](https://www.youtube.com/@Pac-Modder): Pac-Man World 3 research
- [YukiKaco](https://github.com/asd9176506911298): level research
- [PinkyHi13](https://www.youtube.com/@PinkyHi13/): game modding
