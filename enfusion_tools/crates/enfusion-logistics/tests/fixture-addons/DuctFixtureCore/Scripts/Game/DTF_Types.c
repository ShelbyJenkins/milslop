// Duct-tale live-suite fixture vocabulary. File content is a test
// contract: the live suite opens this file by its relative path and
// compiles it as part of readiness, so edits here must track the suite.

enum DTF_EFixturePhase
{
	IDLE = 0,
	ACTIVE,
	COMPLETE
}

class DTF_FixtureTypes
{
	static const string FIXTURE_TAG = "duct-tale-fixture";

	static string PhaseName(DTF_EFixturePhase phase)
	{
		if (phase == DTF_EFixturePhase.IDLE)
			return "idle";
		if (phase == DTF_EFixturePhase.ACTIVE)
			return "active";
		if (phase == DTF_EFixturePhase.COMPLETE)
			return "complete";
		return "unknown";
	}
}
