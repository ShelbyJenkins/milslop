// Base-world play and Workbench previews share the environment and free camera
// without starting a host coordinator or mode module.
class MS_ScenarioWorkbenchPreview
{
	protected IEntity m_Host;
	protected MS_ScenarioWorldRootEntity m_Root;
	protected MS_ArenaEntity m_Arena;
	protected RV_PlayZoneComponent m_PlayZone;
	protected RV_PlayZoneSelectionComponent m_Selection;
	protected ref MS_MatchContext m_Context;
	protected ref MS_MatchOwnershipService m_Ownership;
	protected ref MS_ArenaContentBuild m_Build;
	protected MS_ScenarioSeaComponent m_Sea;
	protected MS_ScenarioWeatherComponent m_Weather;
	protected ref MS_RiverCurrentOverrides m_RiverCurrents = new MS_RiverCurrentOverrides();
	protected SCR_EditorManagerEntity m_Editor;
	protected SCR_CameraEditorComponent m_EditorCamera;
	protected SCR_DebugCameraCore m_DebugCamera;
	protected vector m_aCameraTransform[4];
	protected bool m_bCameraStarted;
	protected bool m_bEditorReady;
	protected bool m_bOpenRequested;
	protected bool m_bFailed;
	protected bool m_bReady;
	protected int m_iStartedAt;

	void Start(IEntity host)
	{
		m_Host = host;
		m_iStartedAt = System.GetTickCount();
		MS_GarbageSystemConfiguration.Clear();
		if (Replication.IsServer()) MS_MatchupCompiler.ReleaseHostCatalog();
		GetGame().GetWorld().GetCurrentCamera(m_aCameraTransform);
#ifdef WORKBENCH
		// The Play world's camera still holds its engine default here. Read
		// the separate authoring world so the debug camera starts at the viewport.
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		if (editor && editor.GetApi() && editor.GetApi().GetWorld())
			editor.GetApi().GetWorld().GetCurrentCamera(m_aCameraTransform);
#endif
		m_PlayZone = RV_PlayZoneComponent.Cast(host.FindComponent(RV_PlayZoneComponent));
		m_Selection = RV_PlayZoneSelectionComponent.Cast(host.FindComponent(RV_PlayZoneSelectionComponent));
		string reason;
		if (!Prepare(reason))
		{
			Fail(reason);
			return;
		}
		GetGame().GetCallqueue().CallLater(Tick, 50, true);
		if (MS_WorldRootEntity.IsBaseWorldOnlyRequested() && Replication.IsServer())
			GetGame().GetCallqueue().CallLater(GrantGameMaster, 1000, true);
	}

	protected void GrantGameMaster()
	{
		SCR_EditorManagerCore core = SCR_EditorManagerCore.Cast(SCR_EditorManagerCore.GetInstance(SCR_EditorManagerCore));
		if (!core) return;
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int playerId : players)
		{
			SCR_EditorManagerEntity editor = core.GetEditorManager(playerId);
			if (!editor) continue;
			if (!editor.HasMode(EEditorMode.EDIT)) editor.AddEditorModes(EEditorModeAccess.BASE, EEditorMode.EDIT);
			editor.SetCanOpen(true, EEditorCanOpen.SCRIPT);
		}
	}

	protected bool Prepare(out string reason)
	{
		reason = "";
		BaseWorld world = m_Host.GetWorld();
		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(world, roots);
		if (roots.Count() != 1)
		{
			reason = "preview requires exactly one MilSlop world root";
			return false;
		}
		m_Root = MS_ScenarioWorldRootEntity.Cast(roots[0]);
		if (!m_Root || !m_PlayZone || !m_Selection)
		{
			reason = "preview requires the scenario world root and RainbowVeil runtime";
			return false;
		}
		// Clients receive the authority's environment through the existing
		// weather/sea replication and only prepare their own camera.
		if (!Replication.IsServer())
			return true;

		array<IEntity> authored = {};
		MS_AuthoringSemanticRegistry.Collect(world, authored);
		MS_MatchupEntity matchup;
#ifdef WORKBENCH
		MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
		if (request && request.GetAction() != MS_EWorkbenchPlayAction.BASE_WORLD_ONLY)
		{
			IEntity target = request.GetTarget();
			if (request.GetAction() == MS_EWorkbenchPlayAction.PREVIEW_ARENA)
				m_Arena = MS_ArenaEntity.Cast(target);
			else
			{
				matchup = MS_MatchupEntity.Cast(target);
				if (matchup) m_Arena = matchup.FindOwningArena();
			}
			if (!m_Arena)
			{
				reason = "preview target is missing or has no owning arena";
				return false;
			}
		}
#endif
		if (m_Arena && !matchup && !ResolveMatchup(authored, matchup, reason))
			return false;

		MS_MatchEnvironmentSpec worldEnvironment;
		MS_MatchEnvironmentSpec matchupEnvironment;
		if (!m_Root.CompileMatchEnvironmentSpec(worldEnvironment, reason))
			return false;
		if (matchup && !MS_ScenarioAssemblyCompiler.CompileMatchupEnvironment(matchup, matchupEnvironment, reason))
			return false;
		MS_MatchWeatherSpec previewWeather = worldEnvironment.m_Weather;
		if (matchupEnvironment && matchupEnvironment.m_Weather && !matchupEnvironment.m_Weather.IsInherit())
			previewWeather = matchupEnvironment.m_Weather;
		if (!MS_ScenarioWeatherComponent.ValidateSpec(previewWeather, -1, reason))
			return false;
		MS_ResolvedMatchEnvironment environment;
		MS_MatchEnvironmentRandomSource random = new MS_MatchEnvironmentRandomSource();
		if (!MS_MatchEnvironmentResolver.Resolve(matchupEnvironment, worldEnvironment, random, environment, reason))
			return false;
		m_Context = new MS_MatchContext();
		m_Context.m_iGeneration = 1;
		m_Context.m_sWorldId = m_Root.GetWorldId();
		m_Context.m_Environment = environment;

		if (m_Arena)
		{
			m_Context.m_sArenaId = m_Arena.GetZoneId();
			if (matchup)
			{
				m_Context.m_sPlaylistEntryId = matchup.ResolveEffectiveMatchupId();
				m_Context.m_sRulesetId = matchup.GetRulesetId();
			}
			// Only selected visual/content authoring is compiled. Teams, spawn
			// zones, warmup areas and a valid match playlist are not prerequisites.
			array<IEntity> owners = {m_Arena};
			array<ref RV_CompiledZoneAuthoring> zones = {};
			if (!RV_ZoneAuthoringCompiler.CompileZones(world, owners, zones, reason))
				return false;
			IEntity overrideHost;
			if (matchup && RV_SettingsComponent.HasAny(matchup))
				overrideHost = matchup;
			if (!zones[0].m_Configuration.ValidateCurtainForOverride(zones[0].m_Veil, overrideHost, reason))
			{
				reason = "invalid_arena_boundary:" + m_Context.m_sArenaId + ":" + reason;
				return false;
			}
			MS_ArenaContentDefinition content = new MS_ArenaContentDefinition();
			if (!content.AppendAuthoredGroups(m_Arena, reason)
				|| !m_Arena.MS_AppendAutoContent(content, reason))
				return false;
			if (!m_PlayZone.ConfigureAuthoredZones(zones)
				|| !m_Selection.SelectZoneById(m_Context.m_sArenaId))
			{
				reason = "RainbowVeil rejected the preview arena";
				return false;
			}
			string overrideKey;
			if (overrideHost)
			{
				overrideKey = matchup.ResolveEffectiveMatchupId();
			}
			if (!m_Selection.SelectOverride(overrideKey, overrideHost)
				|| !m_PlayZone.SetRuntimeAvailable(true) || !m_PlayZone.IsReady())
			{
				reason = "RainbowVeil rejected preview settings";
				return false;
			}
			m_Ownership = new MS_MatchOwnershipService(m_Host);
			if (!m_Ownership.OnMatchCreated(m_Context, reason))
				return false;
			// Build the same fresh combat props as a real match, without ever
			// constructing warmup content or starting the mode lifecycle.
			// Preview bypasses host configuration, which normally retires these
			// originals. An arena preview must still have a combat-only world.
			array<string> retiredArenas = {};
			array<int> retiredWarmups = {};
			if (!MS_ScenarioContentOriginals.Retire(world, retiredArenas, retiredWarmups, reason))
				return false;
			m_Build = new MS_ArenaContentBuild(content, m_Context);
		}
		else
		{
			m_PlayZone.SetRuntimeAvailable(false);
		}
		MS_ScenarioMatchEnvironment application = new MS_ScenarioMatchEnvironment();
		if (!m_RiverCurrents.Apply(matchup, reason, m_Arena))
			return false;
		if (!application.ApplyForMatch(m_Context, reason))
			return false;
		m_Sea = MS_ScenarioSeaComponent.Resolve(reason);
		if (!m_Sea || !m_Sea.Initialize(worldEnvironment.m_Sea, reason) || !m_Sea.Apply(m_Context, reason))
			return false;
		m_Weather = MS_ScenarioWeatherComponent.Resolve(reason);
		if (!m_Weather || !m_Weather.Apply(m_Context, reason))
			return false;
		return true;
	}

	protected bool ResolveMatchup(array<IEntity> authored, out MS_MatchupEntity selected, out string reason)
	{
		selected = null;
		reason = "";
		array<MS_MatchupEntity> enabled = {};
		foreach (IEntity entity : authored)
		{
			MS_MatchupEntity matchup = MS_MatchupEntity.Cast(entity);
			if (!matchup || MS_ArenaEntity.FindOwningArena(matchup) != m_Arena)
				continue;
			if (matchup.IsAuthoringEnabled())
				enabled.Insert(matchup);
		}
		if (enabled.Count() > 1)
		{
			reason = "arena has multiple enabled matchups; use Preview Matchup in " + m_Arena.GetName();
			return false;
		}
		if (enabled.Count() == 1)
			selected = enabled[0];
		return true;
	}

	protected void Tick()
	{
		if (!m_bFailed && !m_bReady)
		{
			string reason;
			MS_EOperationStatus status = MS_EOperationStatus.SUCCEEDED;
			if (m_Build)
				status = m_Build.Poll(reason);
			if (status == MS_EOperationStatus.FAILED)
				Fail(reason);
			else if (status == MS_EOperationStatus.SUCCEEDED)
			{
				m_bReady = true;
				Print("MS_PREVIEW event=ready gameplay=disabled");
			}
			else if (System.GetTickCount() - m_iStartedAt > 120000)
				Fail("arena content build timed out");
		}
		if (System.IsConsoleApp())
			m_bEditorReady = true;
		else
			PrepareCamera();
		if ((m_bReady || m_bFailed) && m_bEditorReady)
		{
			// Respawn creates a separate loading placeholder before the host
			// starts. Normal possession removes it; a bodyless preview must
			// release it explicitly, including its SFX mute, once its view is ready.
			SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.Cast(
				m_Host.FindComponent(SCR_RespawnSystemComponent));
			if (respawn)
				respawn.DestroyLoadingPlaceholder();
			if (ArmaReforgerLoadingAnim.IsOpen())
				return;
			if (!m_bFailed && m_Arena)
			{
				string movementFailure;
				if (!MS_ScenarioWallMovement.Trigger(m_Host, movementFailure))
					Fail(movementFailure);
			}
			Print("MS_PREVIEW event=view_ready loading=closed gameplay=disabled");
			if (!m_bFailed && m_Sea && m_Weather)
			{
				string seaFailure;
				if (!m_Sea.Start(m_Context, seaFailure) || !m_Weather.Start(m_Context, seaFailure))
					Fail(seaFailure);
				else
					MS_MatchTimedEffectComponent.StartAll();
			}
			GetGame().GetCallqueue().Remove(Tick);
		}
	}

	protected void PrepareCamera()
	{
		if (!m_bCameraStarted)
		{
			m_DebugCamera = SCR_DebugCameraCore.Cast(SCR_DebugCameraCore.GetInstance(SCR_DebugCameraCore));
			if (m_DebugCamera)
			{
				if (SCR_EditorManagerEntity.IsOpenedInstance())
					m_bCameraStarted = true;
				else
				{
					m_DebugCamera.CreateCamera(m_aCameraTransform);
					m_bCameraStarted = m_DebugCamera.GetCamera() != null;
					if (m_bCameraStarted)
						PlaceCamera(SCR_ManualCamera.Cast(m_DebugCamera.GetCamera()));
				}
			}
		}
		if (m_bEditorReady)
			return;
		if (!m_Editor)
		{
			m_Editor = SCR_EditorManagerEntity.GetInstance();
			if (m_Editor)
			{
				if (Replication.IsServer())
				{
					m_Editor.AddEditorModes(EEditorModeAccess.BASE, EEditorMode.EDIT);
					m_Editor.SetCanOpen(true, EEditorCanOpen.SCRIPT);
				}
				m_Editor.GetOnRequest().Insert(OnEditorRequest);
				m_Editor.GetOnOpened().Insert(OnEditorOpened);
				m_Editor.GetOnClosed().Insert(OnEditorClosed);
			}
		}
		if (m_Editor && m_Editor.HasMode(EEditorMode.EDIT)
			&& !m_Editor.IsInTransition() && !m_Editor.IsModeChangeRequested()
			&& m_Editor.CanOpen() && m_bCameraStarted)
		{
			if (m_Editor.GetCurrentMode() != EEditorMode.EDIT)
			{
				m_Editor.SetCurrentMode(EEditorMode.EDIT);
				return;
			}
			bool openGameMaster = MS_WorldRootEntity.IsBaseWorldOnlyRequested();
#ifdef WORKBENCH
			MS_WorkbenchPlayRequest request = MS_WorkbenchPlayRequest.Get();
			if (request) openGameMaster = request.StartsInGameMaster();
#endif
			if (openGameMaster && !m_bOpenRequested)
			{
				m_Editor.Open(false);
				m_bOpenRequested = true;
				return;
			}
			SCR_ManualCamera camera;
			if (m_Editor.IsOpened())
				camera = SCR_CameraEditorComponent.GetCameraInstance();
			else if (!m_bOpenRequested)
				camera = SCR_ManualCamera.Cast(m_DebugCamera.GetCamera());
			if (camera && GetGame().GetCameraManager().CurrentCamera() == camera)
			{
				m_bEditorReady = true;
				return;
			}
		}
		if (System.GetTickCount() - m_iStartedAt > 60000)
		{
			m_bEditorReady = true;
			Print("MS_PREVIEW event=camera_failed reason=game_master_or_debug_camera_unavailable", LogLevel.ERROR);
		}
	}

	protected void OnEditorRequest(bool opening)
	{
		if (!GetGame() || !GetGame().GetCameraManager())
			return;
		// First opening uses native preferences; later changes hand off the current view.
		if (opening && !m_bEditorReady)
			return;
		CameraBase camera = GetGame().GetCameraManager().CurrentCamera();
		if (camera)
			camera.GetWorldTransform(m_aCameraTransform);
	}

	protected void OnEditorOpened()
	{
		if (m_EditorCamera)
			m_EditorCamera.GetOnCameraCreate().Remove(OnEditorCameraCreated);
		m_EditorCamera = SCR_CameraEditorComponent.Cast(
			SCR_CameraEditorComponent.GetInstance(SCR_CameraEditorComponent));
		if (!m_EditorCamera)
			return;
		if (m_bEditorReady)
		{
			m_EditorCamera.SetInitTransform(m_aCameraTransform);
			m_EditorCamera.GetOnCameraCreate().Insert(OnEditorCameraCreated);
			if (m_EditorCamera.GetCamera())
				OnEditorCameraCreated(m_EditorCamera.GetCamera());
		}
		if (m_DebugCamera)
			m_DebugCamera.DeleteCamera();
	}

	protected void OnEditorCameraCreated(SCR_ManualCamera camera)
	{
		// Native initialization and restored camera data can replace the spawn
		// transform. Apply the handoff after both, once per editor opening.
		PlaceCamera(camera);
		if (m_EditorCamera)
			m_EditorCamera.GetOnCameraCreate().Remove(OnEditorCameraCreated);
	}

	protected void PlaceCamera(SCR_ManualCamera camera)
	{
		if (!camera)
			return;
		camera.SetWorldTransform(m_aCameraTransform);
		camera.SetDirty(true);
	}

	protected void OnEditorClosed()
	{
		// Game Master can give a base-world player control of a character.
		// Otherwise return the viewpoint to the native free camera.
		if (!GetGame() || !m_DebugCamera)
			return;
		PlayerController controller = GetGame().GetPlayerController();
		if (controller && controller.GetControlledEntity())
			return;
		m_DebugCamera.CreateCamera(m_aCameraTransform);
		PlaceCamera(SCR_ManualCamera.Cast(m_DebugCamera.GetCamera()));
	}

	protected void Fail(string reason)
	{
		m_bFailed = true;
		ClearContent();
		if (m_Selection)
			m_Selection.SelectOverride("", null);
		if (m_PlayZone)
			m_PlayZone.SetRuntimeAvailable(false);
		PrintFormat("MS_PREVIEW event=failed reason=%1 action=stop_play_and_fix_preview gameplay=disabled", reason, level: LogLevel.ERROR);
		GetGame().RequestClose();
	}

	protected void ClearContent()
	{
		m_RiverCurrents.Reset();
		if (m_Sea)
			m_Sea.Stop(m_Context);
		if (m_Weather)
			m_Weather.Stop(m_Context);
		if (m_Build)
			m_Build.Cancel();
		m_Build = null;
		if (m_Ownership)
		{
			m_Ownership.CloseMatch();
			m_Ownership.DisposeMatch();
		}
		m_Ownership = null;
		m_Context = null;
	}

	void Stop()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Tick);
			GetGame().GetCallqueue().Remove(GrantGameMaster);
		}
		if (m_EditorCamera)
			m_EditorCamera.GetOnCameraCreate().Remove(OnEditorCameraCreated);
		m_EditorCamera = null;
		if (m_Editor)
		{
			m_Editor.GetOnRequest().Remove(OnEditorRequest);
			m_Editor.GetOnOpened().Remove(OnEditorOpened);
			m_Editor.GetOnClosed().Remove(OnEditorClosed);
		}
		m_Editor = null;
		if (m_DebugCamera && m_bCameraStarted)
			m_DebugCamera.DeleteCamera();
		m_DebugCamera = null;
		ClearContent();
	}
}
