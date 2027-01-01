# Building Custom Maps

This guide documents the format, naming rules, workflow, and current **engine and map editor limits** for custom skirmish and campaign maps in Gardens of Kadesh.

---

## 1. Map Types & Directory Layout

### Skirmish Maps
Skirmish maps are discovered from `GameData/MultiPlayer/<mapName>/<mapName>.level` (as well as `~/homeworld-maps/` for `.level` and `.hwmap` files).

A skirmish map directory contains:
- `<mapName>.level` — main level definition (title, `MissionSphere` entries, lighting, sensors bounds, inline `Ships`/`Resources`/`Derelict`/`Hazard` entries, exclusions).
- `*.missphere` — referenced by `MissionSphere` lines in the `.level` file.
- `*.dist` — asteroid/dust/gas distribution files referenced by `.missphere` or `Resources` entries.
- `<mapName>.bmp` *(optional)* — preview image.

### Skirmish Bundle Format (`.hwmap`)
Exporting with a `.hwmap` extension creates a single self-contained bundle (`#HWMAP 1`) that packs:
- `<mapName>.level`
- All referenced `.missphere` files
- All referenced (and sibling) `.dist` files
- Optional `<mapName>.bmp` (base64-encoded)

> **Important:** Directories ending in `.hwmap` inside `MultiPlayer/` are **ignored** by the skirmish map scanner (`edTryAddSkirmishMap`). Plain `.level` imports now strip the extension properly and extract to `MultiPlayer/<mapName>/<mapName>.level`.

### Naming Rules (Skirmish)
Enforced by `editorValidateSkirmishName()` in [Editor.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Editor.c#L550):
- Must be **1–63 characters** long.
- Must **not** start with `.`.
- Allowed characters: `A–Z`, `a–z`, `0–9`, `_`, `-`.
- Must **end with the player count digit `2`–`8`** (e.g., `MyMap4`, `custom_coliseo2`).
- Must not duplicate an existing skirmish map name (case-insensitive).

---

## 2. Engine & Editor Limits

| Category | Limit | Constant / Source | Notes |
| --- | --- | --- | --- |
| **Players (Skirmish / MP)** | **2–8** | `MAX_MULTIPLAYER_PLAYERS` ([MaxMultiplayer.h:12](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/MaxMultiplayer.h#L12)) | Encoded as trailing digit `2`–`8` in skirmish map name. |
| **Nebulae** | **8** | `NEB_MAX_NEBULAE` ([Nebulae.h:17](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Nebulae.h#L17)) | Hard cap in `nebNebulae[8]`. Additional `nebGo()` calls log a warning and are ignored. |
| **Tendrils per nebula chunk** | **3** | `NEB_MAX_TENDRILS` ([Nebulae.h:18](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Nebulae.h#L18)) | Fixed per-chunk tendril slots. |
| **Hazard Zones** | **32** | `MAX_HAZARD_ZONES` ([LevelLoad.c:2694](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/LevelLoad.c#L2694)) | Extra `Hazard` zones beyond 32 are ignored. |
| **Tracked Planet/World Derelicts** | **3** | `UNIV_NUMBER_WORLDS` ([Universe.h:57](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Universe.h#L57)) | `universe.world[]` is fixed at 3 for savegame compatibility; extra `worldRender` derelicts still render from `universe.DerelictList`. |
| **Live-tracked Editor Objects** | **1024** | `MAX_LIVE_ED_OBJECTS` ([LevelLoad.c:55](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/LevelLoad.c#L55)) | Maximum objects tracked simultaneously for live move/delete sync in the editor. |
| **Files per `.hwmap` Bundle** | **128** | `MAP_BUNDLE_MAX_FILES` ([MapBundle.h:22](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/MapBundle.h#L22)) | Includes main `.level`, `.missphere`, `.dist`, and optional `.bmp`. |
| **Discovered Skirmish Maps** | **64** | `ED_MAX_SKIRMISH_MAPS` ([Editor.c:2033](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Editor.c#L2033)) | Maximum skirmish maps shown in the editor browser. |
| **Undo Stack Depth** | **32** | `ED_UNDO_DEPTH` ([Editor.h:15](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Editor.h#L15)) | Editor undo history entries. |
| **Map Name Length** | **127 chars** (63 validated for skirmish) | `MAP_BUNDLE_NAME_MAX` ([MapBundle.h:19](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/MapBundle.h#L19)) | Leaf names cannot contain `/`, `\`, `..`, or leading `.`. |
| **Map Title Length** | **159 chars** | `MAP_BUNDLE_TITLE_MAX` ([MapBundle.h:20](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/MapBundle.h#L20)) | Parsed from `[Map Title]` header line. |
| **File Path Length** | **511 chars** | `MAP_BUNDLE_PATH_MAX` / `ED_PATH_MAX` ([MapBundle.h:21](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/MapBundle.h#L21), [Editor.h:16](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Editor.h#L16)) | Applies to import/export and level paths. |
| **Editor UI Row Text** | **159 chars** | `ED_ROW_MAX` ([Editor.h:17](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/Editor.h#L17)) | Display truncation limit in editor panels. |

### Nebulae in Live Editing
- Placing a **Nebula** resource in the editor calls `nebGo()`, which consumes one of the `8` slots in `nebNebulae[]`.
- Currently, deleting or moving an already-placed nebula via `levelClearLiveResourceTag()` clears its `Resource` entries from `universe.ResourceList`, **not** its `nebNebulae[]` slot.
- Once 8 `nebGo()` calls occur in a single session, additional nebulae are skipped with a warning until the map is reloaded. Reloading resets `numNebulae` to `0`.

---

## 3. Asset Dependencies & Validation

When reloading a skirmish map in the editor (`edReloadLiveMission()` in [editorui.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/SDL/editorui.c#L721)):
- The editor checks that `MultiPlayer/<mapName>/<mapName>.level` and **every `.missphere` referenced by a `MissionSphere` entry** exist **before** tearing down the running session.
- If a file is missing, the editor keeps your current session open, pauses simulation, and displays the missing filename in the status bar.
- During level loading ([LevelLoad.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/LevelLoad.c#L1892)), both `scriptPreMissionSphereCB()` and `scriptSetMissionSphereCB()` check `fileExists()` and log a warning instead of failing if a `.missphere` file is absent.
- During `.hwmap` export ([MapBundle.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/MapBundle.c)), referenced `.missphere` and `.dist` files are resolved from the source `.level` directory (case-insensitive on POSIX) or the VFS; files that cannot be found are omitted. Always keep `.missphere` and `.dist` files alongside your `.level` before exporting.

---

## 4. AI Points (`AIPoint`)

An **`AIPoint`** is an invisible, named 3D coordinate marker placed in a `.level` or `.missphere` file. It does not spawn a physical object in the world — instead, it is registered with the KAS scripting system via `kasLabelledVectorAdd()` so mission scripts and AI logic can reference that location by name.

### Syntax
```text
AIPoint <label>, <x>, <y>, <z>[, <w>]
```
Parsed by `scriptSetAIPointCB()` in [LevelLoad.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/LevelLoad.c#L1600):
- **`label`** — unique identifier (up to `KAS_MAX_LABEL_LENGTH` characters, no spaces) used by scripts to look up the point.
- **`x`, `y`, `z`** — world-space coordinates.
- **`w`** *(optional)* — extra float value (commonly used as an angle/heading or parameter; defaults to `0.0`).

### Do AI Points Control the Skirmish AI?
**No.** An `AIPoint` has **zero automatic effect** on its own — the engine does not automatically steer AI fleets toward it, assign it as a priority goal, or treat it as an objective.

- **Standard skirmish AI** ignores `AIPoint` entries completely. It makes decisions dynamically by scanning the universe (blobs, resources, enemy ships, and motherships). Adding an `AIPoint` to a skirmish map will not make the AI send ships there or defend it.
- **Campaign / single-player scripts (KAS)** explicitly look up an `AIPoint` by its label using `kasVectorPtr()` / `kasVectorPtrIfExists()`. Only when a script references that exact label does the point do anything.

### Common Uses (in Campaign / Scripted Missions)
- **Scripted destinations:** telling a specific AI team in a mission script to move, patrol, or rally at a named coordinate.
- **Spawning & hyperspace gates:** marking where scripted ships enter or hyperspace out. Points whose label starts with `GATE` are automatically picked up as static hyperspace gates in [HS.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/HS.c#L842), using the optional `w` value as rotation.
- **Camera / cutscene targets:** positioning the camera at mission start or during scripted sequences (e.g., via `kasVectorPtrIfExists()` in [SinglePlayer.c](file:///media/nvmd1/projects/gardens-of-kadesh/src/Game/SinglePlayer.c#L4209)).
- **Objective & trigger anchors:** serving as a fixed reference point for distance checks or waypoint indicators in mission logic.
- **Related markers:** `AIPath` (ordered sequence of waypoints), `AIBox` (axis-aligned volume), and `AISphere` (spherical volume) serve the same script-only role for paths and regions.

---

## 5. Editor Hotkeys Quick Reference

| Key | Action |
| --- | --- |
| **`F5`** | Toggle **Playtest** mode (snapshots level doc, unpauses simulation, restores on stop). |
| **`F6`** | Go to `X, Y, Z` coordinates. |
| **`F8`** | Open/close Mission Settings. |
| **`F9`** | Toggle/hide the **editor overlay** (note: `F9` is *not* playtest; use `F5` to playtest). |
| **`F10`** | Open/close Ship Editor. |
| **`Ctrl+S`** | Save / export map. |
| **`Ctrl+Z`** | Undo (up to `32` steps). |
| **`Delete`** | Delete selected entity. |
| **`+` / `-`** | Adjust ship/resource count, hazard radius, or **planet derelict scale** (`0.10x`–`10.0x`). |

### Planet Derelict Scaling
Planet (`worldRender`) derelicts (`Homeworld`, `AngelMoon`, `AngelMoon_clean`, `PlanetOfOrigin`, `PlanetOfOrigin_scarred`) support per-instance visual scaling via an optional `scale(<float>)` token in the trailing `misc` field of a `Derelict` line:
```text
Derelict Homeworld, 0.0, 0.0, 0.0, 0.0, 0.0, 0, ?, scale(1.50)
```
In the map editor, select any planet derelict and press **`+` / `-`** to adjust its scale live (clamped to `0.10x`–`10.0x` in the editor, `0.05x`–`20.0x` when loaded from `.level`). Non-planet derelicts ignore per-instance scaling to keep collision geometry accurate.

---

## 6. Troubleshooting Checklist

1. **Map doesn't appear in skirmish list:** Confirm the directory name does **not** end in `.hwmap`, contains `<mapName>.level` matching the directory name, and ends with a player count digit `2`–`8`.
2. **"Cannot load map: missing `<file>.missphere`"**: Ensure all `.missphere` files listed in `MissionSphere` lines (and their `.dist` files) are present in `GameData/MultiPlayer/<mapName>/`.
3. **Extra nebulae stop appearing during editing:** You hit the `8` nebula slot limit for the current session; save and reload the map to reset `numNebulae`.
4. **Exporting to share:** Prefer saving as a `.hwmap` bundle from a complete `MultiPlayer/<mapName>/` directory so all `.missphere`, `.dist`, and optional `.bmp` files are packed together.
