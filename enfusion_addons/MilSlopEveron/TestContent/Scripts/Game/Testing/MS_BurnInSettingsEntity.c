[EntityEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Timing copied into the temporary world by Run-MS_MatchCheck. Edit the MS_BurnInSettings prefab before launching.")]
class MS_BurnInSettingsEntityClass : GenericEntityClass {}

class MS_BurnInSettingsEntity : GenericEntity
{
	[Attribute("0", UIWidgets.EditBox, "Shared and per-match warm-up countdown in seconds.", "0 300 1", category: "Match check")]
	int m_iWarmupSeconds;

	[Attribute("1", UIWidgets.EditBox, "Live duration of every enabled matchup in seconds.", "1 7200 1", category: "Match check")]
	int m_iTimeLimitSeconds;

	[Attribute("0", UIWidgets.EditBox, "Aggressive Loitering wait after combat spawns, in seconds.", "0 60 1", category: "Match check")]
	int m_iMatchStartDelayAfterSpawnSeconds;

	[Attribute("0", UIWidgets.EditBox, "Result presentation before teardown, in milliseconds.", "0 600000 1000", category: "Match check")]
	int m_iCompleteDurationMs;

	[Attribute("0", UIWidgets.EditBox, "Race wait after the first finisher, in seconds.", "0 300 1", category: "Match check")]
	int m_iFinishWaitSeconds;

	[Attribute("0", UIWidgets.CheckBox, "Survivor ends with wall progress instead of the live timer. Leave disabled for the quick timed rotation.", category: "Match check")]
	bool m_bFinishWithWall;

	[Attribute("0", UIWidgets.EditBox, "Weather and sea transition duration in seconds. Zero changes immediately; nonzero weather blends must satisfy the native minimum and fit the live round.", "0 7200 1", category: "Match check")]
	int m_iTransitionSeconds;

	[Attribute("60", UIWidgets.EditBox, "Seconds Run-MS_BurnIn-Visuals' camera takes to turn a full circle above the arena centre.", "1 3600 1", category: "Visuals check")]
	int m_iCameraTurnSeconds;
}

modded class MS_HostComponent
{
	override protected bool IsHeldForValidation(WorldTimestamp now)
	{
		string matchLimit;
		if (System.GetCLIParam("msBurnInMatchLimit", matchLimit)
			&& m_Coordinator.GetPhase() == MS_EHostPhase.SELECTING)
		{
			MS_HostSnapshot snapshot = m_Coordinator.BuildSnapshot(false);
			if (snapshot.m_iMatchSequence >= matchLimit.ToInt())
				return true;
		}
		if (System.IsCLIParam("msBurnInWaitForClient")
			&& m_Coordinator.GetPhase() == MS_EHostPhase.LOBBY
			&& GetConnectedPlayerCount() == 0)
			return true;
		return super.IsHeldForValidation(now);
	}
}
