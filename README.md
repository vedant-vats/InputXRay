# Input X-Ray

A free Unreal Engine editor plugin that tells you, in plain words, why a key press did not fire your Enhanced Input action.

You press a key in Play-In-Editor and the panel follows it step by step: from Slate through the game viewport, the player controller and your mapping contexts to the action's triggers and whatever binds to it. It stops at the first step that kept the key and tells you what to change.

Status: early development (0.1.0, beta). Compiles on Unreal Engine 5.6 and 5.7 (Win64). Tested by hand in Play-In-Editor in a 5.6 first-person project. Expect rough edges, and please report what it gets wrong.

## What's in this repo

| Folder | What it is |
|--------|------------|
| `Plugins/InputXRay` | The plugin. Needs only Enhanced Input. |
| `Plugins/InputXRayCommonUI` | Optional add-on, **experimental**. For projects that use Common UI: lets Input X-Ray read Common UI's input mode and UI action bindings. It compiles on 5.6 and 5.7 but has not yet been tested in a running project. |

## Install (UE 5.6 or 5.7)

The plugin ships as source, so your project must be able to compile C++.

1. Close the Unreal editor.
2. Copy `Plugins/InputXRay` into your project's `Plugins` folder (create the folder if it doesn't exist), so you have `<YourProject>/Plugins/InputXRay/InputXRay.uplugin`.
3. Optional, only if your project already uses Common UI: also copy `Plugins/InputXRayCommonUI`. Enabling it also enables Common UI, which changes how input is routed, so don't add it to projects that don't use Common UI.
4. If your project is Blueprint-only, add one C++ class first (in the editor: Tools > New C++ Class > None > Create), so the project has a `Source` folder and can build plugins.
5. Build the editor target, `Development Editor`, `Win64`:
   - **JetBrains Rider or Visual Studio:** open the `.uproject` (or the generated solution) and build `Development Editor | Win64`.
   - **Terminal:**

     ```
     "<UE>\Engine\Build\BatchFiles\Build.bat" <YourProject>Editor Win64 Development "-Project=<path>\<YourProject>.uproject" -WaitMutex
     ```

     `<UE>` is your engine folder, for example `C:\Program Files\Epic Games\UE_5.6` or `C:\Program Files\Epic Games\UE_5.7`.
   - Or just open the `.uproject`: the editor offers to build the missing modules.
6. Open the editor. Input X-Ray is enabled when you open the project. If it isn't, enable **Input X-Ray** in Edit > Plugins and restart. Enable **Input X-Ray: Common UI** there too if you copied it (it is off by default).

The same source builds on both engine versions; nothing needs to be changed by hand.

## Use

1. Open **Tools > Debug > Input X-Ray**. The top bar shows a red "Recording" dot while Play-In-Editor runs.
2. Click inside the game window, then press the key that isn't working.
3. The middle of the panel shows what happened to that press:
   - a heading like **Space Bar → Jump**, with the time, how long you held it and which game window got it
   - six step cards: Key, UI focus, Common UI, Controller, Mapping contexts, Action. The card where the key stopped is red, and the cards after it say "Never reached"
   - **Why Jump didn't fire**: one plain sentence, a short list of fixes, a button that opens the asset to change, and **Copy report**
4. The left column lists recent presses. Repeat presses of the same key with the same result share one row with a count (×12). Click a row to see it; click the top row to go back to following new presses.
5. The right column shows the player's mapping contexts with their priority (the one that stopped the key is red), the input mode and Common UI's state.
6. **Show details** holds the technical view: every step with its engine-level explanation, each mapping of the key, and the raw key log.

The PIE client picker in the top bar filters the panel to one game window when you run several clients. The panel keeps the last 50 presses.

## The steps

A press is followed through these steps, in the order the engine runs them:

| # | Step | What is checked |
|---|------|-----------------|
| 1 | Raw input | Slate received the key (an input preprocessor of our own that never consumes anything). |
| 2 | Keyboard focus / Cursor | Keyboard focus was inside a game window (for mouse buttons: the cursor was over it, or it had capture). |
| 3 | Input preprocessors | No other `IInputProcessor` consumed the key. |
| 4 | Slate widgets | No widget returned Handled before the game viewport (from `FSlateDebugging` input routing events). |
| – | Input mode | Information only: the player controller's last `SetInputMode`, and Common UI's input mode and mouse capture when the Common UI add-on is enabled. |
| 5 | Game viewport client | `UGameViewportClient::InputKey` passed the key on (its `OnInputKey` event fired, or the player controller got the key), or why not. |
| 6 | Player input | The player controller's `PlayerInput` registered the press. |
| 7 | Mapping contexts | Which added contexts map the key, in priority order, and whether each mapping is live after input-mode filtering, key profiles, player remaps and consumption by higher-priority mappings. |
| 8 | Action triggers | Which live actions reached Triggered; if none did, why (hold time, tap time, chords, pause, ignored-until-release). |
| 9 | Bindings | Whether anything in the player's input stack binds to the events the action produced. |

## Which causes are proven

Every step that stops a key is tagged:

- **seen**: Input X-Ray read the exact state that stops the key, at the moment of the press, and watched the key stop at that step. Treat it as fact.
- **deduced**: the key stopped at that step, but the engine gives no way to watch the reason directly. Input X-Ray names the most likely cause from what it could see. Treat it as a strong lead, and check it.

| Step | Cause | Proof | How it is known |
|------|-------|-------|-----------------|
| Keyboard focus | No game window had keyboard focus; the key went to another widget (named) | seen | Slate user focus path at the press |
| Input preprocessors | Another input preprocessor consumed the key (named by its debug name) | seen | `FSlateDebugging` routing event `OnPreProcessInput` |
| Slate widgets | A UMG widget inside the game returned Handled first (widget and Blueprint named) | seen | `FSlateDebugging` routing events, in order |
| Slate widgets | An editor widget around the game window handled it first (usually an editor or PIE shortcut) | seen | Same; the widget is outside the game viewport |
| Slate widgets | The game viewport widget was disabled | seen | Same |
| Slate widgets | Slate never offered the key to the game viewport | seen | Same |
| Game viewport client | The viewport ignores input (`IgnoreInput()`; Set Input Mode UI Only does this) | seen | `IgnoreInput()` read just before the key arrived |
| Game viewport client | Common UI was in Menu input mode without viewport mouse capture, so its router blocked game input | seen | Common UI add-on: `CanProcessNormalGameInput()` and the active input mode, read just before the key arrived |
| Game viewport client | A Common UI hold action listens for the key and keeps it (action and widget named) | deduced | Common UI add-on: active UI action bindings for the key; the router's own decision is not observable |
| Game viewport client | A Common UI action that consumes input ran for the key (action and widget named) | deduced | Same |
| Game viewport client | Common UI viewport client, and the Common UI add-on is not enabled | deduced | Viewport client class; the router is not read |
| Game viewport client | Common UI let game input through, yet the key still stopped (console, `OnOverrideInputKey`, `OnRerouteInput`, unreachable widget, another player's binding) | deduced | Process of elimination |
| Game viewport client | Alt+Enter toggled fullscreen | deduced | Key and modifiers; the toggle itself is not observable |
| Game viewport client | A custom viewport client's `InputKey` kept the key | deduced | `OnInputKey` never fired, the player controller never got the key, and no known cause applied |
| Player input | No local player owns the input device | seen | `GetLocalPlayerFromInputDevice` |
| Player input | The local player has no player controller yet | seen | Local player state |
| Player input | The in-game console was open | seen | Console state |
| Player input | The viewport passed the key on but `PlayerInput` never registered it (`OnOverrideInputKey`, a `PlayerController::InputKey` override, platform user filtering) | deduced | `PlayerInput` key state stayed up |
| Mapping contexts | No `PlayerInput`, or it is not `EnhancedPlayerInput` | seen | Player controller state |
| Mapping contexts | No mapping contexts are added for the player | seen | Enhanced Input's applied contexts, read by reflection |
| Mapping contexts | No added context maps the key (contexts that map it but were never added are named) | seen | Applied contexts and loaded context assets |
| Mapping contexts | The mapping is skipped by the context's input mode query | seen | Context settings and the player's current input mode |
| Mapping contexts | The mapping belongs to a different key profile | seen | Player mappable key settings |
| Mapping contexts | The player's key settings remap the key | seen | Player mapped keys |
| Mapping contexts | Hidden by a higher-priority mapping that consumes lower-priority mappings (which one is named) | seen | Enhanced Input's rebuild rules applied to the applied contexts |
| Mapping contexts | Should be live but is not in the player's mapping list yet (pending rebuild) | deduced | Rules and the live list disagree |
| Action triggers | Ignored until release: the key was down when the mappings were rebuilt | seen | Enhanced Input's live mapping `bShouldBeIgnored` flag |
| Action triggers | The game was paused and the action has Trigger When Paused off | seen | World pause state and action setting, sampled while held |
| Action triggers | A chord action was never active during the press | seen | Chord action's trigger state, sampled while held |
| Action triggers | Hold trigger: released before the hold time | seen | Trigger threshold and measured hold time |
| Action triggers | Tap trigger: held longer than the tap time | seen | Trigger threshold and measured hold time |
| Action triggers | The action never started (modifiers or actuation threshold zeroed the value) | deduced | No trigger events were ever seen |
| Action triggers | The action started but never triggered (other trigger types) | deduced | Trigger events seen, with each trigger's debug state |
| Bindings | The action produced events but nothing in the player's input stack binds to them | deduced | Scan of the input stack's Enhanced Input components when the key is released |

## Limits

- Editor only. The runtime modules are left out of Shipping builds, and the tracker only starts inside the editor's Play-In-Editor sessions.
- Slate routing comes from `FSlateDebugging`, which is compiled out of Test and Shipping builds.
- Mapping contexts are read through reflection of Enhanced Input's internal properties. If a future engine renames them, the panel says it could not read them instead of guessing.
- Gamepad buttons go through the same steps. Analog axes are not tracked.
- Bindings made outside Enhanced Input components (for example custom input processing in C++) are not seen, so the Bindings step is always marked deduced.
- Only Win64 has been built and tested.

## License

MIT. See [LICENSE](LICENSE).
