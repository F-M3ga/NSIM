# NSIM - Npc Source Inspect Menu

Look at a character, open the menu, press **Inspect**. NSIM shows every part of that character -
head, FaceGen, eyes, hair, brows, mouth, body, hands, feet, genitals and other skin addons, overlays,
worn items, body morphs, physics, collision and skeleton - with:

- **where it comes from**: the record and every plugin that touches it, the file, loose or archive, and the **MO2 mod**;
- **what it overrides**: the mods / archives whose copy lost;
- **what is wrong**, in plain words, with a fix.

NSIM only reads. It never changes the game, your files or your saves.

## Requirements

- SKSE64 for your game version (SE 1.5.97, AE 1.6.x / 1.7.x, VR through CommonLibSSE-NG)
- Address Library for SKSE Plugins
- SKSE Menu Framework (for the menu; without it only the console command works)
- Optional: Mod Organizer 2 (shows which mod a file comes from), RaceMenu (body morphs), CBPC / Faster HDT-SMP (physics checks)

## Menu pages

| Page | What |
|---|---|
| Dashboard | Inspect buttons, last result, your setup (MO2, RaceMenu, CBPC, FSMP, NBCPP), simple / advanced switch |
| Inspect NPC | "What is wrong" (every problem with a fix) + the full tree with sources |
| NPC Files | Every file the character uses - plugins, archives (BSA), FaceGen, meshes, .tri, textures, SMP xml, skeleton, the INIs / configs that change it (SPID _DISTR, KID, Base Object Swapper, SkyPatcher, BodyGen, RaceMenu, FSMP, CBPC, OBody, NBCPP) and your game INIs / plugins.txt - each with the mod, the winning copy on disk and every losing copy on disk. Filter, group by mod, open in Explorer, copy the list (pastes into Excel) |
| Nearby NPCs | Checks every loaded character around you and lists who has problems |
| Files and Mods (Advanced) | MO2 / archive setup, look up any file |
| Settings | Checks on/off, notifications (master + per kind: inspect, problems only, scan, report, errors, setup; bundled with a cooldown), log level, scan radius, MO2 instance (advanced) |
| Log | Log level 0-3, filter, colours, open NSIM.log, copy |
| Help | What you see in game -> which check, rule ids |

"Show advanced details" (Dashboard / Settings) adds full paths, all plugins per record, texture formats,
vertex counts, notes, and the advanced page. Off = only what is wrong and where it comes from.

## Console

`nsim` (console selection or crosshair), `nsim me`, `nsim show`, `nsim report`, `nsim scan`, `nsim files`, `nsim log 0-3`, `nsim notify on|off`, `nsim help`.

## Logging

`Documents\My Games\Skyrim Special Edition\SKSE\NSIM.log`, levels:

- 0: errors and warnings only
- 1: normal (default): start-up, MO2 / archive setup, every inspect / scan / report summary
- 2: detailed: every finding, every config file that names the character, MO2 search steps, unreadable files, notifications
- 3: debug: every file lookup with winner / losers / disk path, every archive opened, capture and analysis timings per section

Each line has a time, the thread id and the level. "Also print in the console" echoes the normal lines to the game console.

Reports (problems, the tree and the full file list with disk paths) go to `Documents\My Games\Skyrim Special Edition\SKSE\NSIM\<name>_<id>.txt`.

## Checks

| Id | What you see | Check |
|---|---|---|
| F1 | Dark face / wrong head | FaceGen head parts do not match the winning NPC record (names the two mods) |
| F2 | Face looks different, neck seam | FaceGen mesh or tint missing |
| F3 | Neck gap, broken face | FaceGen made with another head mesh (vertex count) |
| F5 | No expressions / sliders | head part .tri missing |
| H1 | Eyes / brows float | High Poly Head with vanilla eyes or brows |
| T1 | **Purple** | diffuse missing = problem, normal map missing = warning, other slots = note (+ which switched-off mod has it) |
| T2 | Blotchy / wrongly lit skin | normal map name (_msn / _n) does not fit the shader (name based, so a warning) |
| T3 | Details do not line up | diffuse and normal from different mods / UV shape |
| T5 | Shimmer at a distance | texture without mipmaps (once per file) |
| S1 | Seam at wrists / ankles | body, hands, feet textures from different mods (note) |
| S2 | Gap at wrists / ankles | hands / feet made for another body type (3BA counts as CBBE, BHUNP as UNP) |
| W1 | Wrong at some weights | _0 or _1 missing while the addon has the weight slider on |
| W2 | Mesh explodes between weights | _0 and _1 shapes / vertex counts differ |
| M0 / M1 | Invisible part | mesh missing / unreadable / old LE mesh |
| K1 | Parts stretch to the floor, dead physics | bones a worn mesh needs are not on the character (FSMP renamed bones count) |
| K2 | Broken physics / animations | XPMSSE lost to an older XPMSSE skeleton |
| B1 | Body sliders do nothing | morphs set (OBody, BodyGen, RaceMenu) but body built without morphs |
| A0-A3 | Missing / clipping outfit | outfit given at runtime, slot mismatch, no addon for this race, outfit for another body |
| P1-P4 | No physics, jitter | SMP xml missing / other mod, CBPC + SMP on the same moving bone, moving bones missing (+ L/R typo hint), DLL not loaded |
| O1 | Purple tattoo / makeup | RaceMenu overlay texture missing |
| D1 | Different outfit / items than in xEdit | a SPID / KID / SWAP / SkyPatcher ini names this character by editor id or `0xID~Plugin` / `Plugin\|ID` (file, line) |
| N1 | Changed at runtime | loaded mesh / texture differs from the file |

Body family (3BA, CBBE, BHUNP, ...) and head type are guesses from names and bones, so A3 / H1 are notes.
The summary lists each finding once ("+N more places" when it repeats). Notes ([i]) are things worth knowing, not errors.

## How "where from" works

- Loose files always beat archives. NSIM checks MO2's overwrite folder and every active mod in priority order.
  The first one that has the file wins, and the rest are listed as "overrides".
- Archives: `sResourceArchiveList` / `sResourceArchiveList2` from the INI, plus `<plugin>.bsa` and `<plugin> - Textures.bsa`
  for every active plugin. NSIM reads SE (LZ4) archives itself.
- Missing files are looked up in switched-off mods and in mods outside the profile, plus `NSIM_KnownPaths.ini`.
- MO2 is found through `usvfs_x64.dll` (portable instance) or the registry / `%LOCALAPPDATA%\ModOrganizer`.
  If that fails, set `[MO2] Instance=` in `NSIM.ini`.

Files are checked as they are on disk **now**. After changing mods, restart the game, then inspect again.

## Building

GitHub Actions (`.github/workflows/build.yml`): CommonLibSSE-NG (alandtse/CommonLibVR, ng branch) + xmake, same as NBCPP and ICDM.
Tests for the parts that do not need the game (nif / dds / bsa / lz4 / MO2 / analysis): `tests/run_tests.sh` (Linux, g++ 13).
