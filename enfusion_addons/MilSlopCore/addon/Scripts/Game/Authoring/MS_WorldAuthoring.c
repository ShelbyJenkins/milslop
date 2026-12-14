// Shared world settings. Arenas and matchups are compiled independently of modes.

[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Typed Mil Slop world root. World-wide settings are authored directly here; parent the game-mode container beneath it.", color: "90 190 255 255", style: "box")]
class MS_WorldRootEntityClass : GenericEntityClass
{
}

class MS_WorldRootEntity : GenericEntity
{
	protected static ref array<MS_WorldRootEntity> s_aRuntimeRoots = {};

	[Attribute("0", UIWidgets.CheckBox, "Play the base world in Game Master without arenas, warm-up areas, matchups, bots or automatic player spawning. Mil Slop plugin launches override this for their Play session. Restart the world after changing this setting.", category: "Mil Slop/World")]
	protected bool m_bBaseWorldOnly;

	bool IsBaseWorldOnly() { return m_bBaseWorldOnly; }

	static bool IsBaseWorldOnlyRequested()
	{
#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		if (request) return request.GetAction() == MS_EWorkbenchPlayAction.BASE_WORLD_ONLY;
#endif
		if (!GetGame())
			return false;
		array<MS_WorldRootEntity> roots = {};
		CollectRegisteredRoots(GetGame().GetWorld(), roots);
		foreach (MS_WorldRootEntity root : roots)
		{
			if (root.IsBaseWorldOnly()) return true;
		}
		return false;
	}

	static bool IsGameplaySuppressed()
	{
		if (IsBaseWorldOnlyRequested()) return true;
#ifdef WORKBENCH
		return IsWorkbenchPreviewRequested();
#else
		return false;
#endif
	}

#ifdef WORKBENCH
	static bool IsWorkbenchPreviewRequested()
	{
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		return request && request.IsPreview();
	}
#endif

	[Attribute("", UIWidgets.EditBox, "Stable loaded-world identifier.", category: "Mil Slop/World")]
	protected string m_sWorldId;

	[Attribute("30", UIWidgets.EditBox, "Default server capacity across all teams. A hosted server uses its configured player limit.", "1 128 1", category: "Mil Slop/World")]
	protected int m_iMaximumPlayers;

	[Attribute("33", UIWidgets.EditBox, "Warm-up countdown in seconds for every matchup. Zero skips the countdown.", "0 300 1", category: "Mil Slop/Warm-up")]
	protected int m_iWarmupSeconds;
	int GetWarmupSeconds() { return m_iWarmupSeconds; }

	[Attribute("", UIWidgets.ResourceNamePicker, "The server picks one image per round for players joining the server. Matchups without a Loading Screen Image use the same pick at match start. Leave empty for Reforger's default image.", "edds", category: "Mil Slop/Transitions")]
	protected ref array<ResourceName> m_aServerJoinImages;
	array<ResourceName> GetServerJoinImages() { return m_aServerJoinImages; }

	[Attribute("", UIWidgets.ResourceNamePicker, "The server picks one image per completed match to show behind the scoreboard on return to warm-up. Leave empty for black.", "edds", category: "Mil Slop/Transitions")]
	protected ref array<ResourceName> m_aPostMatchImages;
	array<ResourceName> GetPostMatchImages() { return m_aPostMatchImages; }

	[Attribute("0.75", UIWidgets.EditBox, "Seconds to fade into and out of each loading screen. The screen is opaque at the phase deadline. Zero uses a cut.", "0 10 0.05", category: "Mil Slop/Transitions")]
	protected float m_fLoadingScreenFadeSeconds;
	float GetLoadingScreenFadeSeconds() { return m_fLoadingScreenFadeSeconds; }

	[Attribute("3", UIWidgets.EditBox, "Minimum seconds each loading screen stays fully opaque before revealing a ready destination. Zero reveals it as soon as it is ready.", category: "Mil Slop/Transitions")]
	protected float m_fLoadingScreenMinimumSeconds;
	float GetLoadingScreenMinimumSeconds() { return m_fLoadingScreenMinimumSeconds; }

	void MS_WorldRootEntity(IEntitySource src, IEntity parent)
	{
		if (s_aRuntimeRoots.Find(this) == -1)
			s_aRuntimeRoots.Insert(this);
	}

	void ~MS_WorldRootEntity()
	{
		int index = s_aRuntimeRoots.Find(this);
		if (index != -1)
			s_aRuntimeRoots.Remove(index);
	}

	string GetWorldId() { return m_sWorldId; }
	int GetMaximumPlayers() { return m_iMaximumPlayers; }

	bool IsValid(out string rejectionReason)
	{
		rejectionReason = "";
		if (m_sWorldId.IsEmpty())
		{
			rejectionReason = "ms_world_id_empty";
			return false;
		}
		if (m_iMaximumPlayers < 1 || m_iMaximumPlayers > 128)
		{
			rejectionReason = "ms_maximum_players_out_of_range";
			return false;
		}
		if (m_iWarmupSeconds < 0 || m_iWarmupSeconds > 300 || m_fLoadingScreenFadeSeconds < 0 || m_fLoadingScreenFadeSeconds > 10
			|| m_fLoadingScreenMinimumSeconds < 0)
		{
			rejectionReason = "ms_transition_timing_out_of_range";
			return false;
		}
		return true;
	}

	static int CollectRegisteredRoots(
		BaseWorld world,
		notnull array<MS_WorldRootEntity> outRoots)
	{
		outRoots.Clear();
		for (int index = s_aRuntimeRoots.Count() - 1; index >= 0; index--)
		{
			MS_WorldRootEntity root = s_aRuntimeRoots[index];
			if (!root || root.IsDeleted())
			{
				s_aRuntimeRoots.Remove(index);
				continue;
			}
			if (world && root.GetWorld() != world)
				continue;
			outRoots.Insert(root);
		}
		return outRoots.Count();
	}
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Runtime", description: "Typed container for the engine-level managers required by a Mil Slop world.", color: "90 190 255 255", style: "box")]
class MS_RuntimeRootEntityClass : GenericEntityClass
{
#ifdef WORKBENCH
	static override bool _WB_CanTranslate(
		WorldEditorAPI api,
		IEntitySource src)
	{
		return false;
	}

	static override bool _WB_CanRotate(
		WorldEditorAPI api,
		IEntitySource src)
	{
		return false;
	}

	static override bool _WB_CanScale(
		WorldEditorAPI api,
		IEntitySource src)
	{
		return false;
	}
#endif
}

class MS_RuntimeRootEntity : GenericEntity
{
}
