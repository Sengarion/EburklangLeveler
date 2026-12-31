# From Lustre Leveler to Orlume Leveler

On 31 December 2026 the Lustre plugins were renamed to **Orlume**, by Holtackers Audio. Orlume Leveler is the plugin that was
published as Lustre Leveler: same sound, same controls, same saved settings.

| | Before | Now |
|---|---|---|
| Name | Lustre Leveler | Orlume Leveler |
| Last / first version | 0.1.0 | 0.1.1 |
| Files | `Lustre Leveler.vst3`, `Lustre Leveler.clap` | `Orlume Leveler.vst3`, `Orlume Leveler.clap` |
| Repository | Sengarion/LustreLeveler | [Sengarion/OrlumeLeveler](https://github.com/Sengarion/OrlumeLeveler) |

The maker was and is "Holtackers Audio".

## What keeps the former name, and why

Hosts store these in every project. If one changed, projects saved with Lustre Leveler would no longer find the plugin or its settings.
They stay for good (`cmake/Plugin.cmake`, `Source/PluginProcessor.h`).

| Identifier | Value | Used for |
|---|---|---|
| VST3 processor ID | `ABCDEF01 9182FAEB 486C7461 4C6C6576` | finding the plugin in VST3 projects |
| VST3 controller ID | `ABCDEF01 1234ABCD 486C7461 4C6C6576` | its settings and interface |
| Manufacturer and plugin code | `Hlta`, `Llev` | JUCE makes both VST3 IDs from them |
| CLAP ID | `ch.holtackers.lustreleveler` | finding the plugin in CLAP projects |
| Bundle ID | `ch.holtackers.lustreleveler` | macOS |
| Root tag of the saved state | `LustreLevelerState` | recognising saved settings |

Parameter IDs, their order, ranges, choices and automation are unchanged, and none of them contains the name.
The CMake options are now `ORLUMELEVELER_...` instead of `LUSTRELEVELER_...`.

## Saved projects

- Projects saved with Lustre Leveler open with Orlume Leveler, with the same settings and automation. The identifiers above are the same, so it works in both
  directions: Lustre Leveler 0.1.0 also reads what Orlume Leveler 0.1.1 saves.
- The plugin keeps nothing outside the project: no settings folder, no preset folder, no registry entries. There is nothing to move.
  Presets saved by your host belong to the plugin's ID and stay with it. Some hosts file them under the plugin's *name*
  instead; there, load them once from the old name's list.

## Upgrading

Don't keep both installed. They have the same IDs, so a host may load either one.

1. Close your host.
2. Delete `Lustre Leveler.vst3` and `Lustre Leveler.clap`, and nothing else, from the folders below.
3. Copy `Orlume Leveler.vst3` or `Orlume Leveler.clap` there.
4. Start your host. If it shows the old name or misses the plugin, let it scan everything again (REAPER: Preferences > Plug-ins >
   VST or CLAP > Clear cache and re-scan).

| | VST3 | CLAP |
|---|---|---|
| macOS | `~/Library/Audio/Plug-Ins/VST3` | `~/Library/Audio/Plug-Ins/CLAP` |
| Windows | `C:\Program Files\Common Files\VST3` | `C:\Program Files\Common Files\CLAP` |
| Linux | `~/.vst3` | `~/.clap` |

The downloads are plain archives without an installer, so nothing is removed for you.

## What was checked (macOS, Apple silicon, 31 December 2026)

| Check | Result |
|---|---|
| Unit tests | 91 of 91 passed |
| pluginval, strictness 10 | passed |
| clap-validator | 33 passed, 0 failed, 0 warnings |
| Compiled identifiers | read from the built plugins: VST3 processor and controller IDs, CLAP ID and bundle ID are the same as in the released version |
| Sound, before and after the rename | bit-identical in 96 renders (44.1 to 192 kHz, mono and stereo, automation, bypass), compared with the released 0.1.0 |
| Saved states | settings saved by Lustre Leveler 0.1.0 load with every parameter as it was, and the other way round; five of those states are now a permanent test |
| Projects | a REAPER 7.86 project with automation and a bypassed plugin, saved with Lustre Leveler 0.1.0, opened with only the renamed plugins installed: VST3 and CLAP load, with the same parameters, automation, bypass and latency |
| Panel | the only pixels that changed are the name, the maker and the version |

## Known limitations

- A plugin slot saved in REAPER keeps the label it was saved with, so an old project may go on showing the former name there. The plugin's own panel shows the new one.
- Old projects were opened in REAPER on macOS only. Windows and Linux builds are compiled, tested and validated by GitHub Actions, not opened in a DAW.
