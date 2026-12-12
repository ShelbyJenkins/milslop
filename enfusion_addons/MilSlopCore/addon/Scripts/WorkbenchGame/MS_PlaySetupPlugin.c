#ifdef WORKBENCH
[WorkbenchPluginAttribute(name: "Mil Slop Play Settings", description: "Saved preferences for Mil Slop match and preview launches.", wbModules: {"WorldEditor"}, category: "Mil Slop/Play")]
class MS_PlaySettingsPlugin : WorldEditorPlugin
{
	[Attribute("0", UIWidgets.CheckBox, "Run the selected matchup's authored warm-up before playing it.")]
	bool m_bIncludeWarmup;

	[Attribute("1", UIWidgets.CheckBox, "Open Game Master for Base World Only, Preview Arena and Preview Matchup.")]
	bool m_bStartInGameMaster = true;

	override void Run() { Configure(); }
	override void Configure()
	{
		bool warmup = m_bIncludeWarmup;
		bool gameMaster = m_bStartInGameMaster;
		if (!Workbench.ScriptDialog("Mil Slop Play Settings", "Launch actions use these preferences without changing the world.", this))
		{
			m_bIncludeWarmup = warmup;
			m_bStartInGameMaster = gameMaster;
		}
	}

	[ButtonAttribute("OK", true)]
	bool Accept() { return true; }
	[ButtonAttribute("Cancel")]
	bool Cancel() { return false; }

	override void OnGameModeEnded() { MS_WorkbenchPlayRequest.Clear(); }
}

class MS_PlaySetup
{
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
			if (api.GetSelectedEntitiesCount() > 0) selected = api.GetSelectedEntity();
			while (selected && !selected.GetClassName().ToType().IsInherited(selectedType))
				selected = selected.GetParent();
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
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Arm(api, selected, action,
			settings.m_bIncludeWarmup, settings.m_bStartInGameMaster);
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
