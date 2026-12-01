# Sonidus UI: song workspace

The plugin is organised around **the song**:

- **Início** is where a song starts: drop a file or pick a recent one.
- The **Estúdio** is where everything else happens, on the open song or on one of its lanes.
- The **Fila** dock shows what is running.
- **Ferramentas** lists every tool, including the ones still to come.

Every feature goes through one **action registry**. Adding a feature therefore never means adding a hard-coded button.

| Início | Estúdio (lane selected, suggestion) |
|---|---|
| ![](screenshots/home.png) | ![](screenshots/studio.png) |
| **Ctrl+K palette** | **Small window (820×560): actions panel collapses to icons** |
| ![](screenshots/palette.png) | ![](screenshots/studio-small.png) |

`mockups/` has the three directions that were proposed (A was chosen) and the old UI (`00-current-*`).

## Layout

```
┌──────┬──────────────────────────────────────────────┬───────────────┐
│ Rail │ Page: Início | Biblioteca | Estúdio | Fila | │ Ações panel   │
│ 76px │       Ferramentas | tool page                │ (Estúdio only)│
│      │                                              │ 284px / 52px  │
├──────┴──────────────────────────────────────────────┴───────────────┤
│ Queue dock (40px): running job · progress · +N na fila · last result │
│                    · Live · engine · Fila                            │
└──────────────────────────────────────────────────────────────────────┘
```

| Part | File | What it does |
|---|---|---|
| NavRail | `plugin/Source/ui/NavRail.*` | Page buttons with a sliding highlight, a badge for active jobs, and settings (gear). |
| HomeView | `ui/HomeView.*` | Hero drop target with a preset and shortcut chips, and recent songs as cards. A card shows the waveform, stem and MIDI chips, and the progress of running jobs. Versions of the same song are grouped. |
| StudioView | `ui/StudioView.*` | Unchanged lane logic. Lanes can now be selected (click, ↑/↓, Esc), and each lane has a `⋯` / right-click menu. |
| ActionsPanel | `ui/ActionsPanel.*` | "Próximo passo sugerido" card, plus actions for the selected lane (**Pista**) and the song (**Música**). |
| ToolsView | `ui/ToolsView.*` | Grid of every action that has a page or is coming soon, grouped by `group`. |
| Tool page | editor | The action's `page` with **Voltar**. The results list sits below it when `pageHeight > 0`. |
| QueueDock | `ui/QueueDock.*` | Always visible. Click the done chip to open the result. |
| CommandPalette | `ui/CommandPalette.*` | Ctrl+K. Searches actions, pages, tools and songs, and ignores accents. Also contains `ShortcutsSheet` (`?` / F1). |

### Pages and settings

- The page is remembered in the setting `page`: `home`, `library`, `studio`, `queue`, `tools` or `tool:<actionId>`.
- The old `toolName`/`tool` settings still open the matching page.
- `inspector` stores the Ações panel preference: -1 auto, 0 collapsed, 1 open.

### Resizing

- The window resizes between 720×500 and 2600×1800. The default is 1200×800.
- Below 1060 px of width, the Ações panel collapses to icons unless the user opened it. `A` toggles it.
- The Início hero drops its icon below 760 px. The subtitle then wraps to two lines, and the shortcut chips hide one by one when they don't fit.
- Song cards reflow into 1–4 columns.

## Design system

All tokens are in `ui/SonidusLookAndFeel.h`.

- **Colours (`Colours::`)**:
  - surfaces: `background`, `sidebar`, `panel`, `panelHi`, `surface4`, `outline`;
  - text: `text`, `textDim`, `textFaint`;
  - accent: `accent`, `accentDim`, `accentSoft`, `accentText`, `selection`;
  - status: `ok`, `warn`, `error`, `midi`.

  The old names are kept, so existing panels pick up the new palette.
- **Spacing (`Space::`)**: `xs` 4, `sm` 8, `md` 12, `lg` 16, `xl` 24, `xxl` 32.
- **Corner radius (`Radius::`)**: `sm` 6, `md` 8, `lg` 12 (cards), `xl` 16 (hero, overlays).
- **Type (`Type::`)**: `caption`, `small`, `body`, `strong`, `subtitle`, `title`, `headline`. Segoe UI is the default typeface.
- **Buttons**: set component properties, then let the LookAndFeel draw them.
  - `b.getProperties().set ("variant", "primary" | "ghost" | "subtle")`
  - `"icon"`: any `Icons` name, drawn left of the text, or alone when the text is empty.
  - `"switch"`: on a `ToggleButton`, draws a pill switch.
- **Icons** (`ui/Icons.*`): `Icons::draw (g, "drums", area, colour)`. These are stroked paths on a 24-unit grid. `Icons::exists(name)` checks a name.
- **Widgets** (`ui/Widgets.*`):
  - `Paint::card`, `progress`, `caption` (uppercase that keeps accents), `kbd`, `iconTile`, `emptyState`, `badge`;
  - `Chip` (styles neutral/ok/accent/midi/outline/warn, clickable with `onClick`);
  - `Smoothed` (eased value);
  - `fadeIn(component)`;
  - `friendlyDate` ("hoje 12:43").
- **Motion**: subtle only.
  - The rail highlight slides.
  - Dock progress is eased.
  - Pages and overlays fade in over about 120 ms.
  - Hovered cards lift slightly.

UI string literals with non-ASCII characters need the `_u` suffix (`"Música"_u`), or they render garbled.

## Keyboard

| Keys | Where | What |
|---|---|---|
| Ctrl K | anywhere | Palette |
| Ctrl O | anywhere | Choose a song to separate |
| Ctrl 1…5 | anywhere | Início · Biblioteca · Estúdio · Fila · Ferramentas |
| ? / F1 | anywhere | Shortcut sheet |
| Esc | tool page / overlays | Back / close |
| Space, Home | Estúdio | Play/pause, back to start (as before) |
| ↑ ↓, Esc | Estúdio | Select / deselect a lane |
| A | Estúdio | Show/collapse the Ações panel |
| *action key* | Estúdio | Any action with a `key` that is available for the current lane/song (M = to MIDI, L = Live, Shift L = all lanes to Live) |

## Extension points (for new features)

### 1. Register an action from your own .cpp

You don't need to edit `PluginEditor`. Add your .cpp to `target_sources` in `plugin/CMakeLists.txt` and register with a static object:

```cpp
#include "ui/Actions.h"

static sonidus::ActionRegistry::Registration reg ([] (sonidus::ActionRegistry& r, sonidus::ActionHost& host)
{
    sonidus::Action a;
    a.id = "bpm_key";                       // same id as the placeholder: replaces "Em breve"
    a.label = "BPM, tom e acordes";
    a.description = "Andamento, tonalidade e cifra da música"_u;
    a.icon = "sharp";                       // see Icons.cpp
    a.colour = sonidus::Colours::warn;
    a.group = "Montar o VS";                // Separar | Transcrever | Montar o VS | Outros
    a.order = 10;

    // Tool page (Ferramentas, Ctrl+K). The registry keeps the component alive.
    auto page = std::make_unique<BpmPanel> (host);
    auto* p = page.get();
    a.pageHeight = 300;                     // > 0: the results list goes under the page; 0: full page
    a.setPageFile = [p] (const juce::File& f) { p->setFile (f); };

    // In the Estúdio.
    a.forSong = [] (const sonidus::ActionContext& c) { return c.songOutput ("Instrumental").existsAsFile(); };
    a.run = [&host] (const sonidus::ActionContext& c)
    {
        host.submit ("bpm_key", c.songOutput ("Instrumental"), {});   // shows up in the queue
        host.notify ("Analisando BPM e tom…"_u);
    };
    a.key = juce::KeyPress ('b');
    a.suggest = [] (const sonidus::ActionContext& c) -> juce::String
    {
        return c.hasDerived ("bpm_key") ? juce::String() : "Descobrir o BPM e o tom desta música?"_u;
    };

    r.add (std::move (a), std::move (page)); // sets a.page to the owned component
});
```

Registrations run once per editor, after the built-in actions. Adding an action with an existing id **replaces** it. A `comingSoon` entry never replaces a real one, so it doesn't matter which runs first.

> **Linking.** A file whose only content is a static `Registration` is referenced by nothing else. MSVC would drop it from `Sonidus_SharedCode.lib`, and the action would silently not exist. `plugin/CMakeLists.txt` links the VST3 and Standalone with `/WHOLEARCHIVE` for that library. Keep that block. I verified it: a test registration was missing from both binaries without the flag and present with it. The Snapshot tool compiles the sources directly and is not affected.

### 2. `Action` fields

See `ui/Actions.h`.

| Field | Used by |
|---|---|
| `id`, `label`, `description`, `icon`, `colour`, `group`, `order` | Everywhere. `order` sorts within a group or list. |
| `page`, `pageHeight`, `setPageFile` | Tool page. Ferramentas and Ctrl+K open it. `setPageFile` preselects the song or lane file when the page is opened from the Estúdio. |
| `comingSoon` | Disabled card with an "Em breve" badge. Also listed under Música in the Estúdio. |
| `forLane(ctx)` | Shown under **Pista** in the Ações panel, in the lane `⋯` / right-click menu and in Ctrl+K when it returns true. |
| `forSong(ctx)` | Shown under **Música** in the Ações panel and in Ctrl+K. The song `⋯` menu on Início is fixed: open, folder, separate again, library. |
| `run(ctx)` | What clicking does in the Estúdio, the lane menu and Ctrl+K. |
| `contextLabel` | Label in the Estúdio lists, when it should differ ("Converter para MIDI"). |
| `key` | Estúdio shortcut. Only fires when the action is available for the current context. Shown as a kbd hint. |
| `suggest(ctx)` / `suggestLabel` | "Próximo passo sugerido" card. The first non-empty one (by order) that the user hasn't dismissed for this song wins. `run` is then called with the same context, which may have **no lane**. |

`ActionContext` holds:

- `song`: the root history entry open in the Estúdio;
- `lane` / `laneIndex`: the selected `StudioView::Track`, or null;
- `derived`: child entries.

Its helpers are `hasLane()`, `laneIs("Drums")`, `isAudioLane()`, `songOutput("Bass")`, `hasMidiFor("Drums")` and `hasDerived(type, instrument)`.

`ActionHost` (the editor) offers `submit`, `openPage`, `openSong`, `notify`, `getSettings`, `getHostBpm`, `getHistory`, `getSession` and `getStudio`.

### 3. Placeholders to replace

Register the same id and the "Em breve" entry disappears.

| id | Label | Group |
|---|---|---|
| `sheet_music` | Partitura | Transcrever |
| `bpm_key` | BPM, tom e acordes | Montar o VS |
| `click_guides` | Click e guias | Montar o VS |
| `audio_fx` | Tratar áudio | Montar o VS |
| `export_vs` | Exportar VS | Montar o VS |

Built-in real actions:

- `separate`;
- `drums2midi` (lane Drums, M);
- `notes2midi` (lanes Piano, Bass, Guitar, Other, Vocals, Lead Vocals, Backing Vocals, M; it also covers the former
  `other2midi` placeholder);
- `live_lane` (L);
- `reveal_lane`;
- `live_all` (Shift L);
- `song_folder`.

### 4. StudioView hooks

These are public and small; the lane logic itself is unchanged.

- `getNumTracks()`, `getTrack(i)`, `getSelectedTrack()`, `selectTrack(i)`, `onSelectionChanged`.
- `onLaneMenu(index, anchor)`: the editor builds that menu from `forLane` actions.
- `sendToLive(i)`, `sendAllToLive()`.

### 5. Merging a branch that still uses the old `tools = { … }` list

The sidebar `tools` vector in `PluginEditor.cpp` is gone. A branch that added `{ "Minha ferramenta", &myPanel }` should instead:

- keep its panel as a member of the editor (or create it in a `Registration`);
- register an `Action` with `page = &myPanel` (or `add(a, std::move(ownedPanel))`), a `group`, an `icon` and a `pageHeight`;
- if the tool replaces one of the "Em breve" entries, use the placeholder id from the table above;
- add `forLane`/`forSong` and `run` if the tool makes sense on an open song or lane;
- add `suggest` if it is a natural next step.

Built-in panels are wired in `SonidusEditor`'s constructor through `BuiltInPages`. A panel that needs editor members can be registered there the same way, with one `registry.add(...)` line.

New engine job types also need a title in `Session.cpp` `titleFor()`. Otherwise the queue shows "Stems".

## Checking the UI without a host

```powershell
plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe out.png page=home
plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe out.png studio=<historyId> select=2 size=820x560
plugin\build\SonidusSnapshot_artefacts\Release\SonidusSnapshot.exe out.png page=home "click=Buscar música ou ação…"
```

The arguments are:

- `page=`: `home`, `library`, `studio`, `queue`, `tools` or `tool:<id>`;
- `studio=<historyId>`;
- `select=<lane>`;
- `size=WxH`;
- `click=<button text>#<n>`;
- `session=<jobs.json>`;
- `file=<path>`.

`SONIDUS_PROBE=x,y` logs the components under that pixel, which helps find stray paint. The tool never launches the engine. It does poll a running one, so fake *running* jobs from `session=` turn into errors when the user's engine is up.
