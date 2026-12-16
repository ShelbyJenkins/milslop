#ifdef WORKBENCH
class MS_PlaySettingsDialog : WorkbenchDialog_OKCancel
{
	[Attribute("0", UIWidgets.CheckBox, "Run warm-up before Play Matchup. A duration override also runs warm-up.")]
	bool m_bIncludeWarmup;

	[Attribute("0", UIWidgets.CheckBox, "Use the test duration for every Play Matchup launch.")]
	bool m_bOverrideWarmupSeconds;

	[Attribute("60", UIWidgets.Slider, "Warm-up countdown in seconds. Zero skips the countdown.", "0 300 1")]
	int m_iWarmupSeconds;

	[Attribute("1", UIWidgets.CheckBox, "Open Game Master for Base World Only, Preview Arena and Preview Matchup.")]
	bool m_bStartInGameMaster = true;

	[Attribute("0", UIWidgets.CheckBox, "Use the test capacity for every Play Matchup launch.")]
	bool m_bOverrideMaximumPlayers;

	[Attribute("30", UIWidgets.Slider, "Total seats across all teams. Each team needs at least one.", "1 128 1")]
	int m_iMaximumPlayers;
}

class MS_PlayMatchupSettingsDialog : MS_PlaySettingsDialog
{
	[Attribute("0", UIWidgets.CheckBox, "Replace the bot share for this matchup only.")]
	bool m_bOverrideBotShare;

	[Attribute("50", UIWidgets.Slider, "Percentage of each team's seats to fill. Humans replace bots. Zero disables bots.", "0 100 1")]
	int m_iBotSharePercent = 50;
}

[BaseContainerProps()]
class MS_PlayBotShare
{
	[Attribute()] string m_sKey;
	[Attribute()] int m_iPercent;
}

[WorkbenchPluginAttribute(name: "Mil Slop Play Settings", description: "Saved preferences for Mil Slop match and preview launches.", wbModules: {"WorldEditor"}, category: "Mil Slop/Play")]
class MS_PlaySettingsPlugin : WorldEditorPlugin
{
	[Attribute("0")] bool m_bIncludeWarmup;
	[Attribute("0")] bool m_bOverrideWarmupSeconds;
	[Attribute("60")] int m_iWarmupSeconds = 60;
	[Attribute("1")] bool m_bStartInGameMaster = true;
	[Attribute("0")] bool m_bOverrideMaximumPlayers;
	[Attribute("30")] int m_iMaximumPlayers = 30;
	[Attribute()] protected ref array<ref MS_PlayBotShare> m_aBotShares = {};

	protected MS_PlayBotShare FindShare(string key)
	{
		foreach (MS_PlayBotShare share : m_aBotShares)
			if (share.m_sKey == key) return share;
		return null;
	}

	protected string MatchupKey(WorldEditorAPI api, MS_MatchupEntity matchup)
	{
		string world;
		api.GetWorldPath(world);
		return world + ":" + matchup.ResolveEffectiveMatchupId();
	}

	int BotShare(WorldEditorAPI api, MS_MatchupEntity matchup)
	{
		MS_PlayBotShare share = FindShare(MatchupKey(api, matchup));
		if (share) return share.m_iPercent;
		return -1;
	}

	override void Run() { Configure(); }
	override void Configure()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api = editor.GetApi();
		IEntitySource selected = MS_PlaySetup.Selection(api, MS_MatchupEntity);
		MS_MatchupEntity matchup;
		if (selected) matchup = MS_MatchupEntity.Cast(api.SourceToEntity(selected));

		MS_PlaySettingsDialog options;
		MS_PlayMatchupSettingsDialog local;
		string prompt = "Select a matchup or one of its children to edit its bot share.";
		MS_PlayBotShare share;
		if (matchup)
		{
			prompt = "Bot share applies only to " + matchup.ResolveEffectiveMatchupId() + ".";
			share = FindShare(MatchupKey(api, matchup));
			local = new MS_PlayMatchupSettingsDialog();
			local.m_bOverrideBotShare = share != null;
			if (share) local.m_iBotSharePercent = share.m_iPercent;
			options = local;
		}
		else options = new MS_PlaySettingsDialog();
		options.m_bIncludeWarmup = m_bIncludeWarmup;
		options.m_bOverrideWarmupSeconds = m_bOverrideWarmupSeconds;
		options.m_iWarmupSeconds = m_iWarmupSeconds;
		options.m_bStartInGameMaster = m_bStartInGameMaster;
		options.m_bOverrideMaximumPlayers = m_bOverrideMaximumPlayers;
		options.m_iMaximumPlayers = m_iMaximumPlayers;
		if (Workbench.ScriptDialog("Mil Slop Play Settings", prompt, options) != 1) return;

		m_bIncludeWarmup = options.m_bIncludeWarmup;
		m_bOverrideWarmupSeconds = options.m_bOverrideWarmupSeconds;
		m_iWarmupSeconds = options.m_iWarmupSeconds;
		m_bStartInGameMaster = options.m_bStartInGameMaster;
		m_bOverrideMaximumPlayers = options.m_bOverrideMaximumPlayers;
		m_iMaximumPlayers = options.m_iMaximumPlayers;
		if (!local) return;
		if (!local.m_bOverrideBotShare)
		{
			if (share) m_aBotShares.RemoveItem(share);
			return;
		}
		if (!share)
		{
			share = new MS_PlayBotShare();
			share.m_sKey = MatchupKey(api, matchup);
			m_aBotShares.Insert(share);
		}
		share.m_iPercent = local.m_iBotSharePercent;
	}

	override void OnGameModeEnded() { MS_WorkbenchPlayRequest.Clear(); }
}

class MS_PlaySetup
{
	static IEntitySource Selection(WorldEditorAPI api, typename selectedType)
	{
		if (!api || api.GetSelectedEntitiesCount() == 0) return null;
		IEntitySource selected = api.GetSelectedEntity();
		while (selected && !selected.GetClassName().ToType().IsInherited(selectedType))
			selected = selected.GetParent();
		return selected;
	}

	static void Launch(MS_EWorkbenchPlayAction action, typename selectedType)
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		WorldEditorAPI api;
		if (editor) api = editor.GetApi();
		if (!api || !api.GetWorld() || api.IsGameMode() || api.IsPrefabEditMode() || api.IsDoingEditAction())
		{
			Refuse("Open a Mil Slop world, stop Play and leave prefab editing before launching.");
			return;
		}
		IEntitySource selected;
		if (action != MS_EWorkbenchPlayAction.BASE_WORLD_ONLY)
		{
			selected = Selection(api, selectedType);
			if (!selected)
			{
				Refuse("Select the arena or matchup to launch, or anything inside it.");
				return;
			}
		}
		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(api.GetWorld(), roots);
		if (roots.Count() != 1 || !MS_ScenarioWorldRootEntity.Cast(roots[0]))
		{
			Refuse("The world needs exactly one Mil Slop scenario root.");
			return;
		}
		MS_ArenaEntity arena;
		if (selected) arena = MS_ArenaEntity.Cast(api.SourceToEntity(selected));
		if (action == MS_EWorkbenchPlayAction.PREVIEW_ARENA)
		{
			array<IEntity> authored = {};
			MS_AuthoringSemanticRegistry.Collect(api.GetWorld(), authored);
			int enabled;
			foreach (IEntity entity : authored)
			{
				MS_MatchupEntity matchup = MS_MatchupEntity.Cast(entity);
				if (matchup && matchup.IsAuthoringEnabled() && matchup.FindOwningArena() == arena) enabled++;
			}
			if (enabled > 1)
			{
				Refuse("This arena has several enabled matchups. Select one and use Preview Matchup.");
				return;
			}
		}
		MS_PlaySettingsPlugin settings = MS_PlaySettingsPlugin.Cast(editor.GetPlugin(MS_PlaySettingsPlugin));
		int maximumPlayers;
		int botShare = -1;
		if (action == MS_EWorkbenchPlayAction.MATCHUP)
		{
			MS_MatchupEntity target = MS_MatchupEntity.Cast(api.SourceToEntity(selected));
			if (!target) { Refuse("The selected matchup is unavailable."); return; }
			if (settings.m_bOverrideMaximumPlayers) maximumPlayers = settings.m_iMaximumPlayers;
			botShare = settings.BotShare(api, target);
		}
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Arm(api, selected, action,
			settings.m_bIncludeWarmup || settings.m_bOverrideWarmupSeconds, settings.m_bStartInGameMaster, maximumPlayers, botShare);
		if (settings.m_bOverrideWarmupSeconds) request.m_iWarmupSeconds = settings.m_iWarmupSeconds;
		editor.SwitchToGameMode(false, true);
		thread DiscardUnclaimed(request);
	}

	protected static void DiscardUnclaimed(MS_WorkbenchPlayRequest request)
	{
		// Native loading runs across editor updates. End callbacks cancel the
		// request; the bound also covers launches that never create a Play world.
		for (int i; i < 1200 && MS_WorkbenchPlayRequest.IsCurrent(request) && !request.IsClaimed(); i++)
		{
			Sleep(100);
			MS_WorkbenchPlayRequest.Get();
		}
		if (MS_WorkbenchPlayRequest.IsCurrent(request) && !request.IsClaimed())
		{
			WorldEditor editor = Workbench.GetModule(WorldEditor);
			if (editor) editor.SwitchToEditMode();
			MS_WorkbenchPlayRequest.Clear();
			Print("MS_PLAY event=failed reason=launch_timeout", LogLevel.ERROR);
		}
	}

	protected static void Refuse(string reason)
	{
		Print("MS_PLAY event=refused reason=" + reason, LogLevel.WARNING);
		Workbench.Dialog("Cannot launch Mil Slop Play", reason);
	}
}

[WorkbenchPluginAttribute(name: "Play Matchup", description: "Play the selected matchup once, then return to World Editor after results and cleanup.", wbModules: {"WorldEditor"}, category: "Mil Slop/Play")]
class MS_PlayMatchupPlugin : WorldEditorPlugin
{
	override void Run() { MS_PlaySetup.Launch(MS_EWorkbenchPlayAction.MATCHUP, MS_MatchupEntity); }
}

[WorkbenchPluginAttribute(name: "Preview Arena", description: "Start a preview of the selected arena without changing world authoring.", wbModules: {"WorldEditor"}, category: "Mil Slop/Play")]
class MS_PreviewArenaPlugin : WorldEditorPlugin
{
	override void Run() { MS_PlaySetup.Launch(MS_EWorkbenchPlayAction.PREVIEW_ARENA, MS_ArenaEntity); }
}

[WorkbenchPluginAttribute(name: "Preview Matchup", description: "Start a preview of the selected matchup and its arena, even when Disabled.", wbModules: {"WorldEditor"}, category: "Mil Slop/Play")]
class MS_PreviewMatchupPlugin : WorldEditorPlugin
{
	override void Run() { MS_PlaySetup.Launch(MS_EWorkbenchPlayAction.PREVIEW_MATCHUP, MS_MatchupEntity); }
}

[WorkbenchPluginAttribute(name: "Base World Only", description: "Play the base map without arena props, warm-up content or matches for this session.", wbModules: {"WorldEditor"}, category: "Mil Slop/Play")]
class MS_BaseWorldOnlyPlugin : WorldEditorPlugin
{
	override void Run() { MS_PlaySetup.Launch(MS_EWorkbenchPlayAction.BASE_WORLD_ONLY, GenericEntity); }
}
#endif
