# Native manual recording candidate — 22 December

The first player-facing integration replaces the Streamlabs detour. The
experimental recorder is a distinct, opt-in PR66 DLL; the existing inert
candidate and main are unchanged. The generator inserts a Speedrun shortcut
using the original registered Time Attack action into the exact reference
native menu, without distributing the original menu asset. The main game's
selection UI and rules remain unchanged.

While Supreme is focused F9 requests native recording and F9 stops it. Windows
Graphics Capture sees only the game's own window and process loopback supplies
game audio. Encoding uses the existing Media Foundation worker, no OBS,
Streamlabs, microphone or whole-desktop capture. Local output is reserved
under LocalAppData/SupremeSpeedrunCompanion/Recordings. Capture failures retain
incomplete media. This is manual only; automatic race events, official time
metadata, dedicated screens and recorded HUD remain separate native milestones.

**Not installable yet.** The source is opt-in and not part of the inert
manifest. Windows build is pending; actual in-game menu dispatch, capture
with real game audio, focus/renderer behavior, compatible installed loader
provenance and rollback remain unverified. Do not install or request an
external test. The next owner test must be a reviewed in-game candidate on a
disposable copy, with no loader replacement or main installation change.
