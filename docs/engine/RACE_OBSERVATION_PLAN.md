# Race observation boundary — P0-T24 design, not a runtime adapter

Status PROPOSED. G1 BLOCKED. No hooks, game memory reads or original-game execution performed. Evidence: ENGINE_MAP.md T24, COMMUNITY_LOADER.md T21–T23, original build fingerprints. Scope is existing Time Attack and later approved category semantics; not a new game mode. Existing IGT remains official; independent QPC RTA separate.

| Candidate observation | Static source | What is not known |
|---|---|---|
| Session prepared/destroyed | original EXE Enter/Exit/Restart/Stop imports, game global allocation/clearing | actual owner-thread lifecycle and object identity |
| Timer begins | 0x7f940 flag +0x10, callers 0x523e4/0x524d1/0x52574 | relation to countdown, first control and human-only race |
| Timer samples | 0x7f6e0 conditional +0.01 accumulator; Player/AI +0xb8 | call cadence, pause/resume, timer unit, selected player |
| Candidate finish | 0x7f9d0 and 0x7f950 dispatch +0x50 to 0x85370 | successful finish vs incomplete/other modes/replay/AI |
| Result visible | 0x8546f row +0x18 and separate EXE/Main_Menu consumer | exact display source and rounding, stable read point |
| Reset/retry/abandon | original EXE existing lifecycle imports and game reset path | reset-to-track does not necessarily reset timer; actual event order |
| File hints | Xinfe USER_REPORTED replay reads/high_times writes | not every-attempt, menu/playback/non-PB false positives |

## Proposed narrow port
Keep per-build addresses only in EngineBridge. On verified owner thread after a naturally executed engine transition, copy bounded typed observations and raw numeric bits to owned values; never call a mutating function to sample, cache native pointers across transitions, call game APIs from a worker or loader initializer, or send raw pointer values in evidence. Version/build identity and explicit valid/unavailable fields, monotonic sequence, independent QPC ticks/frequency, adapter-defined session generation and stable attempt ID. Source evidence classified as candidate until G2. Current contracts/observation.hpp remains unchanged, no native capabilities enabled. No generic event-polling or hooking architecture accepted before owner-thread validation.

Proposed lifecycle: prepared establishes new generation; verified human control release begins an attempt; reset-to-track only event; genuine restart ends previous attempt and prepares a new ID; confirmed finish freezes independent clocks; separately observe result display and retain video until evidence visible. Playback/menu transitions invalidate borrowed state and cannot produce live attempts. Duplicate/stale event rejected, invalid/missing coverage reported rather than synthesized. Use existing session model only with validated adapter events; no conversion of a row flag into a finish event. Worker receives copied values/IDs, never engine pointers. Database, media and archive I/O off engine callback.

## Future G2 controlled observations (after G1 and separate review)
Compare a normal live race and non-PB finish, multiple restarts before/after countdown, fall/reset-to-track, abandon, menu/replay viewing, pause if supported, AI race with human selected, different track/difficulty and permitted weather. Establish exact human identity, generation, natural event ordering, observed raw accumulator and displayed digits, QPC boundaries; record supported renderer/FPS/refresh and repeat at representative 60/120/144/240Hz if possible. Do not change physics or intentionally alter timing. Correlate existing high_times/replay hints only; absence not proof. Capture log metadata and optional screen evidence, no private player rows. Acceptance: repeatable matched start/finish semantics, no false finish/start on non-live or incomplete transitions, exact display precision with documented rounding, no unsafe pointer access or regression/overhead. Unknown cases disable affected capability. G1 must pass first; owner test not requested for this native observation plan yet.

T25: add scheduler observation candidates from ENGINE_MAP.md (EXE elapsed-time-derived count, processed count clamp, actual virtual game dispatch, independent render cadence, raw player accumulator and displayed result). Under G2 after G1, compare naturally occurring stalls and representative FPS caps without injecting delays or altering gameplay. Record both computed and executed update counts if safe, selected human and game mode, QPC, raw timer bits and displayed digits. Do not infer missed-step policy or IGT rounding until observed. No native observation implemented.

T26: scheduler Paint outside step loop; EXE owner +0xc separate from candidate DLL timer +0xc. Candidate direct minute/second/centisecond formatter identified (ENGINE_MAP.md); under reviewed G2 correlate human identity/mode, raw float bits, rendered digits, row and final screen separately, exact rounding and non-PB finish. Natural stalls only. No native observation implemented.

T28: RTTI-backed Checkpoint1/Checkpoint2 callbacks and distinct Finishpoint vtable slot mapped; timer terminal branches distinguish complete and incomplete checkpoint slots but share flags. On_Screen_Display vtable and text dispatch corroborated. Human selection vs AI/replay, actual legitimate finish and authoritative displayed result require G2 observation; no hooks or conversion enabled. See ENGINE_MAP.md.

T29: RTTI confirms AI_Player derives from Player (shared timer and result callback), Ghost/Net derive Player_Base; Replay_Controller derives Player_Controller. A Player cast is not human proof. Separate original completion argument and row time computation; checkpoint-count global candidate. G2 requires controlled runtime identity and final display correlation after G1. No speculative hook or authoritative conversion.

T30: shared Player+0x14c is replay-related, with Replay.dat construction and replay-duration formatting path, not human controller proof. Separate Race_Controller cast and name-based 0x3c row lookup observed; trace concrete controller owner/lifecycle and compare raw IGT, replay duration, row value and actual final result after G1. No new observation hook.

T31: trace original EXE Game::Make_Text_Results() row+0x18 conversion, completed/incomplete string branches, leading zero/punctuation and string vector insertion; Main_Menu text-line consumption. Observe final screen digits vs raw timer/row value across controlled game modes after G1; don't conflate row+0x31 with valid human finish. Race/Replay controller vtables differ; selected-object lifecycle still unproven. See ENGINE_MAP.md exact RVAs.

T32: trace conditional result regeneration in EXE Game::Cycle diagnostic path and alternate caller with mode-like 3..4 condition. Do not use result text generation as finish-event uniqueness proof. Race_Controller cast skips one spatial adjustment branch, not a human-identity predicate. Exact runtime relation still requires G1/G2 controlled observation.

T33: dirty-state candidate byte written even on missing named result row, and cycle helper copies/ranks result rows. Compare actual object identity and lifecycle, completed human event, rendered official result and raw timer only after G1; dirty-state/regeneration/rank list is not attempt proof. See ENGINE_MAP.md.

T33 supplementary: exported Enter Input* argument and selected Keyboard/Mouse/Joystick provenance to Player+0x114 traced statically. Do not conflate input-state write +0x10 with result-regeneration state; verify actual input class/selected player across restart, replay, AI and menu transitions after G1. See ENGINE_MAP.md.

T34 static evidence: AI-owned input object independently allocated, typed AI_Player_Input and replaced/deleted through AI+0x1cc, passed to common Player wrapper. Runtime validation must check actual class/ownership and selected player throughout AI/replay/restart transitions. No authoritative result or input observer enabled.

T35: nonnull input forwarding and null reset wrapper differ; null argument skips assignment, so input presence alone cannot establish current human control. Alternate and vector-input result producers need mode-specific runtime correlation after G1. See ENGINE_MAP.md.

## T36 identity constraints
The candidate finish-result slot +0x50 is shared by Player and AI_Player. A finish event alone must not establish human identity. After G1, independently correlate selected player/controller identity, instance generation and mode-specific result producer, including AI, replay and restart transitions. Null reset wrapper presence is not a reliable ownership signal. Existing official IGT remains authoritative; no hook or runtime admission.

T37: candidate owner+0xb8 callback with receiver+0x1c dispatch slot+0x50; owner+0x144 selected-object equality branch requires dynamic identity/lifetime and mode-specific official IGT confirmation. See ENGINE_MAP.md. G1 still blocked.

T38: selected-object helper uses generic tree Parent import; trace owner+0x144 producer and lifetime before human identity. Result-row conversion contains negative approx -1/60 constant and unsigned divisions, so compare exact source semantics against official displayed time before promoting any IGT formula. G1/G2 blocked.

T39: COMMUNITY-001 revision1 requires engine-loaded track/difficulty before pre-start and through result, per attempt/leg; stale/unknown fail closed for proposed proof. Read-only asset inventory confirms nine race track/difficulty pairs plus Practice/Easy; not runtime evidence. G1/G2 remain blocked; no hooks. Trace selected vs actually loaded resource, verify transitions and official IGT.

T40: candidate level path and directory storage owner+0xa8/+0xb8 linked to Level_Data.txt composition; no successful resource-open or runtime loaded identity proof. Player/AI +0x38 getter links result row to timing accumulator; observer_config producer still not human identity. See ENGINE_MAP. Per-leg claim binding is caller-supplied only; sequence/timebase, actual coverage, adapter identity and replay parsing remain gated under COMMUNITY-001. No G1/G2 change.

T41: two path source branches in original DLL (descriptor fields vs global strings), Observer2 role evidence and multiple result-row producers documented in ENGINE_MAP. Actual loaded resource, human controller, authoritative IGT and lifecycle still unresolved. Track interval claims only compare supplied time domains and endpoints; actual coverage and native observation remain G1/G2/G3/G4 gated.

## T53 offline event ledger
The versioned diagnostic accepts synthetic observations only. Known reference fingerprints and the PR66 fixture do not enable a native producer. The observer consumes copied event values and emits one record per event, without callbacks, file I/O, game reads, retained event history or upload. The fixture renderer logs the event, role, sequence, generation and raw clock sample. On a completed attempt it also logs the independent RTA interval (GO to finish) and separately supplied display IGT. IGT uses normalized display punctuation and preserves the supplied fractional digit count, including trailing zeroes; there is no accumulator-to-official-time conversion.

A retry requires a fresh generation and a fresh GO; reset-to-track leaves the current GO boundary unchanged. AI events cannot advance a human attempt. Replay and menu observations discard pending race state. An outcome requires an eligible finish and a separate valid display observation in the same generation. Duplicate/stale events are dropped; sequence gaps, clock regressions/frequency changes and missing or invalid observations fail closed. Run `ctest --output-on-failure -R P0_race_observation_fixture` in the configured build directory. This is diagnostic only; G1/G2 and all native admission remain unchanged.

## T54 replayable synthetic fixtures

Run `supreme_diagnostic --race-fixture < trace.txt` (cmd.exe or a POSIX shell), or pipe
`Get-Content trace.txt | .\supreme_diagnostic.exe --race-fixture` (PowerShell).
The default invocation remains unchanged. The command accepts only an opted-in
synthetic trace on stdin and never opens files or inspects running processes.

Begin with `SSC_RACE_FIXTURE 1`. Each subsequent line is
`sequence generation kind role ticks frequency_hz`; append
`minutes seconds fractional_digits fraction` for `result_display` only. Fields use
single ASCII spaces and unsigned decimal integers; `fraction` contains the digits'
numeric value, so `0 42 3 70` represents `0:42.070`. The current input limit is
256 event rows with at most 160 bytes per line before its line ending. Example:

```text
SSC_RACE_FIXTURE 1
1 1 prepared selected_human_time_attack 1000 1000
2 1 go selected_human_time_attack 2000 1000
3 1 finish selected_human_time_attack 44100 1000
4 1 result_display selected_human_time_attack 44500 1000 0 42 3 70
```

Malformed traces, unknown schema and invalid observer transitions return exit 2 with
a row-numbered error where applicable and no stdout. Stale and ignored non-player
events are ledger records, not outcomes. This format is neither a native adapter nor
an evidence export. Windows x86 CI runs the opt-in CLI case under the existing
CTest Debug/Release matrix as `P0_race_trace_cli`, without a game or launcher.

G1 next step: use the existing no-install Windows baseline checklist for a disposable
copy. The previously supplied hashes identify Display Config 1.8.0 and Keyboard
Persistence 0.1, not the actually loaded PR66-compatible launcher/proxy. Record the
actual launcher distribution/version and proxy SHA-256, with release/source
provenance if known; optionally confirm the loaded module via ordinary Windows
listing, without elevation. Compare with reviewed loader provenance before even
considering separately approved installed-disabled testing and rollback. Reuse
the prior successful bindings check when that setup is unchanged. Do not copy
SSC into the game or replace its proxy for this prerequisite.
