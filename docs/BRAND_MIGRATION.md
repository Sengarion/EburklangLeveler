# From Lustre Leveler to Eburklang Leveler

On 31 December 2026 the Lustre plugins were renamed to **Eburklang**, by Holtackers Audio. Eburklang Leveler is the plugin that was
published as Lustre Leveler: same sound, same controls, same saved settings. Version 0.1.1 was released for a few hours as
Orlume Leveler; its files must be removed too before installing.

| | Before | Now |
|---|---|---|
| Name | Lustre Leveler (0.1.1: Orlume Leveler) | Eburklang Leveler |
| Last / first version | 0.1.0 (Orlume: 0.1.1) | 0.1.2 |
| Files, up to 0.1.0 | `Lustre Leveler.vst3`, `Lustre Leveler.clap` | `Eburklang Leveler.vst3`, `Eburklang Leveler.clap` |
| Files, 0.1.1 | `Orlume Leveler.vst3`, `Orlume Leveler.clap` | `Eburklang Leveler.vst3`, `Eburklang Leveler.clap` |
| Repository | Sengarion/LustreLeveler, then Sengarion/OrlumeLeveler | [Sengarion/EburklangLeveler](https://github.com/Sengarion/EburklangLeveler) |

The maker was and is "Holtackers Audio".

## What keeps the former name, and why

Hosts store these in every project. If one changed, projects saved with an earlier name would no longer find the plugin or its settings.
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
The CMake options are now `EBURKLANGLEVELER_...` (up to 0.1.0 `LUSTRELEVELER_...`, in 0.1.1 `ORLUMELEVELER_...`).

## Saved projects

- Projects saved with Lustre Leveler or Orlume Leveler open with Eburklang Leveler, with the same settings and automation. The
  identifiers above are the same, so it works in both directions: 0.1.0 and 0.1.1 also read what Eburklang Leveler saves.
- The plugin keeps nothing outside the project: no settings folder, no preset folder, no registry entries. There is nothing to move.
  Presets saved by your host belong to the plugin's ID and stay with it. Some hosts file them under the plugin's *name*
  instead; there, load them once from the old name's list.

## Upgrading

Don't keep an old one installed. They all have the same IDs, so a host may load any of them.

1. Close your host.
2. Delete these, and nothing else, from the folders below: `Lustre Leveler.vst3`, `Lustre Leveler.clap`, `Orlume Leveler.vst3`
   and `Orlume Leveler.clap`. You will have only the ones of the versions and formats you installed.
3. Copy `Eburklang Leveler.vst3` or `Eburklang Leveler.clap` there.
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
| Compiled identifiers | read from the built plugins: VST3 processor and controller IDs, CLAP ID and bundle ID are the same as in the released versions |
| Sound, before and after the rename | bit-identical in 96 renders (44.1 to 192 kHz, mono and stereo, automation, bypass), compared with the released Orlume Leveler 0.1.1 |
| Saved states | settings saved by Lustre Leveler 0.1.0 load with every parameter as it was, and the other way round; five states saved by it are a permanent test |
| Projects | REAPER 7.86 projects with automation and a bypassed plugin, saved with Lustre Leveler 0.1.0 and with Orlume Leveler 0.1.1, opened with only the renamed plugins available: VST3 and CLAP load, with the same parameters, automation, bypass and latency as with the old plugin |
| Panel | the name and the space it takes in the header changed; nothing overlaps or is cut off, at the smallest, default and largest size |

## Known limitations

- A plugin slot saved in REAPER keeps the label it was saved with, so an old project may go on showing the former name there. The plugin's own panel shows the new one.
- Old projects were opened in REAPER on macOS only. Windows and Linux builds are compiled, tested and validated by GitHub Actions, not opened in a DAW.
