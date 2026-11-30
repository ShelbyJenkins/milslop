# Localized Low Gravity - Test Content

Optional Workbench worlds, diagnostic components and fixture prefabs for
[Localized Low Gravity](../README-TECHNICAL.md).

Open [the test project](LocalizedLowGravityTestContent.gproj) in Workbench and
choose a world.

- [Sphere authoring](Worlds/Testing/LLG_GravityAreaAuthoringTest/LLG_GravityAreaAuthoringTest.ent).
- [Trigger lifecycle](Worlds/Testing/LLG_TriggerGravityTest/LLG_TriggerGravityTest.ent).
- [Rigid-body distribution](Worlds/Testing/LLG_GravityDistributionTest/LLG_GravityDistributionTest.ent).
- [Native character tuning](Worlds/Testing/LLG_CharacterTuningTest/LLG_CharacterTuningTest.ent).

A project that uses these fixture prefabs or worlds depends on this test
project (`516387B9076B40FE`) explicitly. A runtime-only user depends on the
reusable gravity project (`922E53352F3F4A35`) and should not add this one.

The character lab contains no scripted player movement or gravity. It is a
native animation-tuning scene, not an implementation of player low gravity.
See the [tuning guide](docs/character-tuning.md).
