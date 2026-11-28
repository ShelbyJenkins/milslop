# Mil Slop warm-up presentation validation

`MS_WarmupPresentationValidation.ent` is the graphical integration fixture for
the MEN and WOMEN warm-up characters. It creates one body for every profile in
the sealed catalog in two rows on
`MpTest_Basic`; the ordinary FFA spawn point places the reviewer in front of the
lineup.

The bodies are not bots and do not pretend to be engine player connections.
The fixture registers deterministic, ineligible connectors through SaltLine's
trusted test seam. Its fixture-only OPZO subclass deterministically seeds each
sealed profile once, while every presentation operation after that seam
remains production behavior:

1. the forced `visual.men` and `visual.women` policies select the matching
   gender while the fixture enumerates every sealed profile exactly once;
2. the production `MS_SpawnLogic.SpawnCharacter` helper creates each
   synthetic, unpossessed display body;
3. OPZO selects and applies a real head/body profile;
4. the Mil Slop adapter selects the profile's gender's Everon warm-up prefab;
5. the production TastyWax generator issues and OPZO retains a unique color;
6. the ordinary AL warm-up event applies that color to the sweater or jacket.

## Run

1. Open
   `$MilSlopTestContent:Worlds/Testing/MS_WarmupPresentationValidation/MS_WarmupPresentationValidation.ent`
   in World Editor, or run
   `tools/Open-World-MS_WarmupPresentationValidation.cmd` from the
   `MilSlopTestContent` project.
2. Use **Play inside viewport** or **Play in fullscreen**. A dedicated server is
   unnecessary for the basic fit review.
3. Wait for
   `MS_WARMUP_PRESENTATION_VALIDATION result=pass` in the log. The body and
   profile counts must match the installed catalog.
4. Inspect every body from the front, side, and rear. Check upper arms, neck,
   waist, skirt hem, hidden body regions, inventory silhouettes, and the
   sweater/jacket tint under the same lighting.

The lineup deliberately remains standing after PASS so it can be inspected.
Leaving play mode deletes the spawned bodies and unregisters the synthetic
connectors.

The fixture proves the production respawn creation path plus the rendered
profile, prefab, slot, and color pipeline. It does not prove player possession,
client ownership, late joining, or remote replication; those remain a small
PeerTool or retail-client acceptance pass.
