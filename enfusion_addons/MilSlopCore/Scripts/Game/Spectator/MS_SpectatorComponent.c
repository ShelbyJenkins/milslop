// Relays a watched player's view through the authority. Third-person orbit
// and named world cameras compute the spectator's view locally.

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Lets a player who is not alive follow a player or named world camera.")]
class MS_SpectatorComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_SpectatorComponent : SCR_BaseGameModeComponent
{
	[Attribute("4", UIWidgets.EditBox, "Third-person spectator orbit distance in metres.", "1 20 0.5", category: "Spectator Camera")]
	protected float m_fOrbitDistance;

	[Attribute("90", UIWidgets.EditBox, "Third-person spectator rotation speed in degrees per second at full input.", "1 360 1", category: "Spectator Camera")]
	protected float m_fOrbitSpeed;

	[Attribute("3", UIWidgets.EditBox, "Seconds a player who dies keeps the view of their own body or wreck before any spectator view starts. Zero switches at once.", "0 30 0.5", category: "Spectator Camera")]
	protected float m_fDeathViewSeconds;

	// Authority: the body each player died in, and when a mode first asked to
	// spectate from it.
	protected ref map<int, IEntity> m_mDeadBodies = new map<int, IEntity>();
	protected ref map<int, float> m_mDeathViewStarts = new map<int, float>();

	// Authority: spectating player id to watched player id.
	protected ref map<int, int> m_mWatchedPlayerIds = new map<int, int>();
	protected ref map<int, string> m_mCameraNames = new map<int, string>();
	protected ref map<int, RplId> m_mEntityTargets = new map<int, RplId>();
	// Authority: SpectateBest's target, cleared by every other spectate call.
	protected ref map<int, IEntity> m_mBestTargets = new map<int, IEntity>();
	protected RplId m_EntityTarget = RplId.Invalid();

	// Local: the player this machine's player watches.
	protected int m_iWatchedPlayerId;
	protected CameraBase m_Camera;
	protected ChimeraCharacter m_HiddenHeadCharacter;
	protected MS_SpectatorCamera m_View;
	protected bool m_bWatched;
	protected bool m_bThirdPerson = true;
	protected bool m_bOrbitInitialized;
	protected vector m_vOrbitAngles;
	protected bool m_bHasViewSample;
	protected vector m_vViewPosition;
	protected vector m_vViewAngles;
	protected float m_fViewFov;

	static MS_SpectatorComponent GetInstance()
	{
		if (!GetGame() || !GetGame().GetGameMode())
			return null;
		return MS_SpectatorComponent.Cast(GetGame().GetGameMode().FindComponent(MS_SpectatorComponent));
	}

	protected bool IsAuthority()
	{
		RplComponent replication = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		return !replication || !replication.IsProxy();
	}

	// A mode asks to spectate on every poll while its player is dead, so the
	// first request marks the death. A bodyless player has no view of their own.
	protected bool IsDeathViewOver(int playerId)
	{
		IEntity body = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		if (!body || m_fDeathViewSeconds <= 0)
			return true;
		float now = GetGame().GetWorld().GetWorldTime() * 0.001;
		if (m_mDeadBodies.Get(playerId) != body)
		{
			m_mDeadBodies.Set(playerId, body);
			m_mDeathViewStarts.Set(playerId, now);
		}
		return now - m_mDeathViewStarts.Get(playerId) >= m_fDeathViewSeconds;
	}

	// Authority. Returns false unless both players are connected and the
	// spectator is not alive, and until the spectator's death view has passed.
	// The mode ends the session before the spectator respawns; calling this
	// again switches the target.
	bool BeginSpectating(int spectatorPlayerId, int targetPlayerId)
	{
		if (!IsAuthority())
			return false;
		PlayerManager players = GetGame().GetPlayerManager();
		if (spectatorPlayerId == targetPlayerId || !players.IsPlayerConnected(spectatorPlayerId)
			|| !players.IsPlayerConnected(targetPlayerId) || IsAlive(players.GetPlayerControlledEntity(spectatorPlayerId))
			|| !IsAlive(players.GetPlayerControlledEntity(targetPlayerId)) || !IsDeathViewOver(spectatorPlayerId))
			return false;

		m_mBestTargets.Remove(spectatorPlayerId);
		int previousTargetPlayerId = m_mWatchedPlayerIds.Get(spectatorPlayerId);
		m_mCameraNames.Remove(spectatorPlayerId);
		m_mEntityTargets.Remove(spectatorPlayerId);
		m_mWatchedPlayerIds.Set(spectatorPlayerId, targetPlayerId);
		SendState(previousTargetPlayerId);
		SendState(targetPlayerId);
		SendState(spectatorPlayerId);
		PointObserver(spectatorPlayerId, targetPlayerId);
		return true;
	}

	// AI has no player camera to relay. Follow its replicated body locally.
	bool BeginEntitySpectating(int spectatorPlayerId, IEntity target)
	{
		if (!IsAuthority() || !IsAlive(target)) return false;
		PlayerManager players = GetGame().GetPlayerManager();
		PlayerController controller = players.GetPlayerController(spectatorPlayerId);
		RplComponent replication = RplComponent.Cast(target.FindComponent(RplComponent));
		if (!controller || !replication || !replication.Id().IsValid()
			|| IsAlive(players.GetPlayerControlledEntity(spectatorPlayerId)) || !IsDeathViewOver(spectatorPlayerId)) return false;
		m_mBestTargets.Remove(spectatorPlayerId);
		int previousTarget = m_mWatchedPlayerIds.Get(spectatorPlayerId);
		m_mWatchedPlayerIds.Set(spectatorPlayerId, -2);
		m_mCameraNames.Remove(spectatorPlayerId);
		m_mEntityTargets.Set(spectatorPlayerId, replication.Id());
		SendState(previousTarget);
		SendState(spectatorPlayerId);
		ObserversSystem observers = ObserversSystem.Cast(ChimeraWorld.CastFrom(GetGame().GetWorld()).FindSystem(ObserversSystem));
		if (observers) observers.InsertObserverMP(controller.GetRplIdentity(), 0, 0, target);
		return true;
	}

	// The named camera is authored in the loaded world on every peer.
	bool BeginCameraSpectating(int spectatorPlayerId, string cameraName)
	{
		if (!IsAuthority() || cameraName.IsEmpty())
			return false;
		PlayerManager players = GetGame().GetPlayerManager();
		MS_SpectatorCamera view = MS_SpectatorCamera.Cast(GetGame().GetWorld().FindEntityByName(cameraName));
		PlayerController controller = players.GetPlayerController(spectatorPlayerId);
		vector transform[4];
		if (!view || !controller || !view.GetView(transform) || !players.IsPlayerConnected(spectatorPlayerId)
			|| IsAlive(players.GetPlayerControlledEntity(spectatorPlayerId)) || !IsDeathViewOver(spectatorPlayerId))
			return false;
		m_mBestTargets.Remove(spectatorPlayerId);
		if (m_mCameraNames.Get(spectatorPlayerId) != cameraName)
		{
			int previousTarget = m_mWatchedPlayerIds.Get(spectatorPlayerId);
			m_mWatchedPlayerIds.Set(spectatorPlayerId, -1);
			m_mEntityTargets.Remove(spectatorPlayerId);
			m_mCameraNames.Set(spectatorPlayerId, cameraName);
			SendState(previousTarget);
			SendState(spectatorPlayerId);
		}
		ObserversSystem observers = ObserversSystem.Cast(ChimeraWorld.CastFrom(GetGame().GetWorld()).FindSystem(ObserversSystem));
		if (observers)
			observers.InsertObserverMP(controller.GetRplIdentity(), 0, 0, view.GetStreamingTarget());
		return true;
	}

	// Authority. Keeps a living target; otherwise picks a teammate (when
	// preferred) before an opponent and a player before a bot. Returns null
	// while nobody is alive or the death view lasts.
	IEntity SpectateBest(int spectatorPlayerId, bool preferTeammates)
	{
		IEntity best = m_mBestTargets.Get(spectatorPlayerId);
		if (IsAlive(best))
			return best;
		PlayerManager players = GetGame().GetPlayerManager();
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.GetInstance();
		string team = teams.GetAssignedTeam(spectatorPlayerId);
		int bestRank = -1;
		array<int> playerIds = {};
		players.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			ConsiderTarget(players.GetPlayerControlledEntity(playerId), preferTeammates && teams.GetAssignedTeam(playerId) == team, best, bestRank);
		}
		MS_BotSpawnProviderComponent bots = MS_DeploymentStateComponent.GetInstance().GetBotProvider();
		if (bots)
		{
			foreach (MS_BotActorBinding binding : bots.GetManagedBotActorBindings())
			{
				ConsiderTarget(binding.m_Actor, preferTeammates && binding.m_sTeamKey == team, best, bestRank);
			}
		}
		if (bestRank < 0)
			return null;
		int targetPlayerId = players.GetPlayerIdFromControlledEntity(best);
		if ((targetPlayerId > 0 && !BeginSpectating(spectatorPlayerId, targetPlayerId))
			|| (targetPlayerId <= 0 && !BeginEntitySpectating(spectatorPlayerId, best)))
			return null;
		m_mBestTargets.Set(spectatorPlayerId, best);
		return best;
	}

	// Authority, for modes without their own spectating: a player who is not
	// alive spectates while waiting for the next match and during the results.
	void SpectateWaitingPlayers()
	{
		MS_DeploymentStateComponent state = MS_DeploymentStateComponent.GetInstance();
		bool results = state.GetMatchPhase() == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE;
		PlayerManager players = GetGame().GetPlayerManager();
		array<int> playerIds = {};
		players.GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			if ((results || state.IsWaitingForNextMatch(playerId)) && !IsAlive(players.GetPlayerControlledEntity(playerId)))
				SpectateBest(playerId, true);
		}
	}

	// Authority.
	void EndSpectating(int spectatorPlayerId)
	{
		if (!IsAuthority())
			return;
		m_mBestTargets.Remove(spectatorPlayerId);
		int targetPlayerId;
		if (!m_mWatchedPlayerIds.Take(spectatorPlayerId, targetPlayerId))
			return;
		m_mCameraNames.Remove(spectatorPlayerId);
		m_mEntityTargets.Remove(spectatorPlayerId);
		SendState(targetPlayerId);
		SendState(spectatorPlayerId);
		PointObserver(spectatorPlayerId, spectatorPlayerId);
	}

	bool HasLocalView() { return m_Camera != null && m_iWatchedPlayerId != 0; }

	// Authority, from the watched player's controller.
	void RelayViewSample(int targetPlayerId, vector position, vector angles, float verticalFov)
	{
		if (!IsAuthority())
			return;
		foreach (int spectatorPlayerId, int watchedPlayerId : m_mWatchedPlayerIds)
		{
			SCR_PlayerController spectator = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(spectatorPlayerId));
			if (watchedPlayerId == targetPlayerId && spectator)
				spectator.MS_ForwardViewSample(targetPlayerId, position, angles, verticalFov);
		}
	}

	// Local, from the owned controller: whom this machine's player watches
	// (zero for nobody) and whether anyone watches them.
	void ApplyState(int watchedPlayerId, bool watched, string cameraName, RplId targetId)
	{
		m_bWatched = watched;
		bool targetChanged = m_iWatchedPlayerId != watchedPlayerId || (watchedPlayerId == -2 && m_EntityTarget != targetId);
		if (!m_iWatchedPlayerId && watchedPlayerId)
			m_bThirdPerson = true;
		m_EntityTarget = RplId.Invalid();
		if (watchedPlayerId == -2) m_EntityTarget = targetId;
		m_View = MS_SpectatorCamera.Cast(GetGame().GetWorld().FindEntityByName(cameraName));
		MS_VehicleSpectatorCamera vehicleView = MS_VehicleSpectatorCamera.Cast(m_View);
		if (vehicleView)
			vehicleView.SetTargetId(targetId);
		if (watched || watchedPlayerId != 0)
			SetEventMask(GetOwner(), EntityEvent.POSTFRAME);
		else
			ClearEventMask(GetOwner(), EntityEvent.POSTFRAME);

		if (targetChanged)
		{
			SetHeadAlpha(m_HiddenHeadCharacter, 0);
			m_HiddenHeadCharacter = null;
			m_bHasViewSample = false;
			m_bOrbitInitialized = false;
		}
		m_iWatchedPlayerId = watchedPlayerId;
		if (watchedPlayerId || !m_Camera)
			return;
		SetHeadAlpha(m_HiddenHeadCharacter, 0);
		// Possession never reselects the player camera after another was set.
		PlayerController controller = GetGame().GetPlayerController();
		if (controller)
			GetGame().GetCameraManager().SetCamera(controller.GetPlayerCamera());
		SCR_ScreenEffectsManager effects = SCR_ScreenEffectsManager.GetScreenEffectsDisplay();
		if (effects)
			effects.MS_SetSpectatorView(false);
		delete m_Camera;
		m_Camera = null;
	}

	// Keep receiving the target's view while orbiting so switching back is immediate.
	void ReceiveViewSample(int targetPlayerId, vector position, vector angles, float verticalFov)
	{
		if (m_iWatchedPlayerId <= 0 || m_iWatchedPlayerId != targetPlayerId)
			return;
		m_vViewPosition = position;
		m_vViewAngles = angles;
		m_fViewFov = verticalFov;
		m_bHasViewSample = true;
	}

	protected IEntity GetFollowTarget()
	{
		if (m_iWatchedPlayerId > 0)
			return GetGame().GetPlayerManager().GetPlayerControlledEntity(m_iWatchedPlayerId);
		if (!m_EntityTarget.IsValid())
			return null;
		RplComponent replication = RplComponent.Cast(Replication.FindItem(m_EntityTarget));
		if (replication)
			return replication.GetEntity();
		return null;
	}

	protected void UpdateFollowView(float timeSlice)
	{
		InputManager input = GetGame().GetInputManager();
		MenuManager menus = GetGame().GetMenuManager();
		bool inputEnabled = !menus.IsAnyDialogOpen() && !menus.GetTopMenu();
		if (inputEnabled)
		{
			input.ActivateContext("PlayerCameraContext");
			if (m_iWatchedPlayerId > 0 && input.GetActionTriggered("SwitchCameraType"))
				m_bThirdPerson = !m_bThirdPerson;
		}
		// Camera samples can arrive before the watched body has streamed in.
		if (m_iWatchedPlayerId > 0 && !m_bThirdPerson && m_bHasViewSample)
		{
			ApplyViewSample(m_iWatchedPlayerId, m_vViewPosition, m_vViewAngles, m_fViewFov);
			return;
		}

		IEntity target = GetFollowTarget();
		if (!target)
			return;
		ChimeraCharacter character = ChimeraCharacter.Cast(target);
		vector focus = target.CoordToParent("0 1.5 0");
		if (character)
			focus = character.EyePosition();
		if (!m_bOrbitInitialized)
		{
			vector initialView[4];
			SCR_Math3D.LookAt(target.CoordToParent("0 2 -4"), focus, vector.Up, initialView);
			m_vOrbitAngles = Math3D.MatrixToAngles(initialView);
			m_bOrbitInitialized = true;
		}
		if (inputEnabled)
		{
			input.ActivateContext("ManualCameraContext");
			m_vOrbitAngles += Vector(input.GetActionValue("ManualCameraRotateYaw"), input.GetActionValue("ManualCameraRotatePitch"), 0) * m_fOrbitSpeed * timeSlice;
			m_vOrbitAngles = m_vOrbitAngles.MapAngles();
			m_vOrbitAngles[1] = Math.Clamp(m_vOrbitAngles[1], -80, 80);
		}

		// A seated target is watched from its vehicle's own third-person distance.
		float distance = m_fOrbitDistance;
		IEntity vehicle = target.GetRootParent();
		SCR_VehicleCameraDataComponent vehicleCamera;
		if (vehicle != target)
			vehicleCamera = SCR_VehicleCameraDataComponent.Cast(vehicle.FindComponent(SCR_VehicleCameraDataComponent));
		SCR_VehicleCameraDataComponentClass vehicleView;
		if (vehicleCamera)
			vehicleView = SCR_VehicleCameraDataComponentClass.Cast(vehicleCamera.GetComponentData(vehicle));
		if (vehicleView)
			distance = Math.Max(distance, vehicleView.m_fDist_Desired);

		vector transform[4];
		Math3D.AnglesToMatrix(m_vOrbitAngles, transform);
		TraceSphere trace = new TraceSphere();
		trace.Start = focus;
		trace.End = focus - transform[2] * distance;
		trace.Radius = 0.15;
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.LayerMask = TRACE_LAYER_CAMERA;
		trace.Exclude = target.GetRootParent();
		float fraction = GetGame().GetWorld().TraceMove(trace, null);
		vector position = vector.Lerp(trace.Start, trace.End, fraction);
		ApplyViewSample(m_iWatchedPlayerId, position, m_vOrbitAngles, GetGame().GetCameraManager().GetThirdPersonFOV());
	}

	protected void ApplyViewSample(int targetPlayerId, vector position, vector angles, float verticalFov)
	{
		if (!m_iWatchedPlayerId || m_iWatchedPlayerId != targetPlayerId)
			return;
		if (!m_Camera)
		{
			m_Camera = CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, GetGame().GetWorld()));
			if (!m_Camera)
				return;
			PlayerCamera playerCamera = GetGame().GetPlayerController().GetPlayerCamera();
			if (playerCamera)
			{
				m_Camera.SetNearPlane(playerCamera.GetNearPlane());
				m_Camera.SetFarPlane(playerCamera.GetFarPlane());
			}
			GetGame().GetCameraManager().SetCamera(m_Camera);
			SCR_ScreenEffectsManager effects = SCR_ScreenEffectsManager.GetScreenEffectsDisplay();
			if (effects)
				effects.MS_SetSpectatorView(true);
		}

		vector transform[4];
		Math3D.AnglesToMatrix(angles, transform);
		transform[3] = position;
		m_Camera.SetWorldTransform(transform);
		m_Camera.SetVerticalFOV(verticalFov);
		// Bodyless spectators never complete the spawn response that normally
		// dismisses this placeholder and restores audio.
		SCR_RespawnSystemComponent respawn = SCR_RespawnSystemComponent.GetInstance();
		if (respawn)
			respawn.DestroyLoadingPlaceholder();

		// Hide the watched head and headgear in first person, as the base game
		// does for a player's own view.
		ChimeraCharacter character = ChimeraCharacter.Cast(GetFollowTarget());
		if (character != m_HiddenHeadCharacter)
			SetHeadAlpha(m_HiddenHeadCharacter, 0);
		m_HiddenHeadCharacter = character;
		if (character && !m_bThirdPerson && vector.Distance(position, character.EyePosition()) < 0.45)
			SetHeadAlpha(character, 255);
		else
			SetHeadAlpha(character, 0);
	}

	// Updates the local spectator view, or sends this player's view to spectators.
	override void EOnPostFrame(IEntity owner, float timeSlice)
	{
		if (m_iWatchedPlayerId > 0 || m_EntityTarget.IsValid())
			UpdateFollowView(timeSlice);
		if (m_View)
		{
			vector viewTransform[4];
			if (m_View.GetView(viewTransform))
				ApplyViewSample(-1, viewTransform[3], Math3D.MatrixToAngles(viewTransform), m_View.GetVerticalFov());
		}
		if (!m_bWatched)
			return;
		CameraBase camera = GetGame().GetCameraManager().CurrentCamera();
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!camera || !controller)
			return;
		vector transform[4];
		camera.GetWorldCameraTransform(transform);
		controller.MS_SendViewSample(transform[3], Math3D.MatrixToAngles(transform), camera.GetVerticalFOV());
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		EndSpectating(playerId);
		array<int> spectatorPlayerIds = {};
		foreach (int spectatorPlayerId, int watchedPlayerId : m_mWatchedPlayerIds)
		{
			if (watchedPlayerId == playerId)
				spectatorPlayerIds.Insert(spectatorPlayerId);
		}
		foreach (int spectatorOfLeaverId : spectatorPlayerIds)
		{
			EndSpectating(spectatorOfLeaverId);
		}
		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	// Tells a player whom they watch and whether anyone watches them.
	protected void SendState(int playerId)
	{
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (!controller)
			return;
		bool watched;
		foreach (int spectatorPlayerId, int watchedPlayerId : m_mWatchedPlayerIds)
		{
			if (watchedPlayerId == playerId)
				watched = true;
		}
		string cameraName = m_mCameraNames.Get(playerId);
		RplId targetId = RplId.Invalid();
		m_mEntityTargets.Find(playerId, targetId);
		MS_VehicleSpectatorCamera vehicleView = MS_VehicleSpectatorCamera.Cast(GetGame().GetWorld().FindEntityByName(cameraName));
		if (vehicleView && vehicleView.GetStreamingTarget())
		{
			RplComponent replication = RplComponent.Cast(vehicleView.GetStreamingTarget().FindComponent(RplComponent));
			if (replication)
				targetId = replication.Id();
		}
		controller.MS_SetSpectatorState(m_mWatchedPlayerIds.Get(playerId), watched, cameraName, targetId);
	}

	// Streams the followed player's surroundings to the spectator.
	// SCR_SpawnRequestComponent keeps this observer on the player's own body.
	protected void PointObserver(int spectatorPlayerId, int followedPlayerId)
	{
		PlayerManager players = GetGame().GetPlayerManager();
		PlayerController spectator = players.GetPlayerController(spectatorPlayerId);
		IEntity followed = players.GetPlayerControlledEntity(followedPlayerId);
		ObserversSystem observers = ObserversSystem.Cast(ChimeraWorld.CastFrom(GetGame().GetWorld()).FindSystem(ObserversSystem));
		if (!spectator || !observers)
			return;
		if (followed)
			observers.InsertObserverMP(spectator.GetRplIdentity(), 0, 0, followed);
		else
			observers.RemoveObserverMP(spectator.GetRplIdentity());
	}

	protected static void ConsiderTarget(IEntity candidate, bool teammate, inout IEntity best, inout int bestRank)
	{
		if (!IsAlive(candidate)) return;
		int rank;
		if (teammate) rank = 2;
		if (GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(candidate) > 0) rank++;
		if (rank > bestRank) { best = candidate; bestRank = rank; }
	}

	protected static bool IsAlive(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		return character && character.GetCharacterController().GetLifeState() != ECharacterLifeState.DEAD;
	}

	protected static void SetHeadAlpha(ChimeraCharacter character, int alpha)
	{
		if (!character)
			return;
		CharacterIdentityComponent identity = CharacterIdentityComponent.Cast(character.FindComponent(CharacterIdentityComponent));
		if (identity)
			identity.SetHeadAlpha(alpha);
		EquipedLoadoutStorageComponent loadout = EquipedLoadoutStorageComponent.Cast(character.FindComponent(EquipedLoadoutStorageComponent));
		IEntity headgear;
		if (loadout)
			headgear = loadout.GetClothFromArea(LoadoutHeadCoverArea);
		if (headgear)
		{
			BaseLoadoutClothComponent cloth = BaseLoadoutClothComponent.Cast(headgear.FindComponent(BaseLoadoutClothComponent));
			if (cloth)
				cloth.SetAlpha(alpha);
		}
	}
}

// Spectator traffic travels on each player's own controller, so the authority
// knows who sent a view and each message reaches only that player's machine.
modded class SCR_PlayerController
{
	void MS_SetSpectatorState(int watchedPlayerId, bool watched, string cameraName, RplId targetId)
	{
		Rpc(MS_RpcDoSpectatorState, watchedPlayerId, watched, cameraName, targetId);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void MS_RpcDoSpectatorState(int watchedPlayerId, bool watched, string cameraName, RplId targetId)
	{
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		if (spectator)
			spectator.ApplyState(watchedPlayerId, watched, cameraName, targetId);
	}

	void MS_SendViewSample(vector position, vector angles, float verticalFov)
	{
		Rpc(MS_RpcAskViewSample, position, angles, verticalFov);
	}

	// Unreliable: the next frame's sample replaces a lost one.
	[RplRpc(RplChannel.Unreliable, RplRcver.Server)]
	protected void MS_RpcAskViewSample(vector position, vector angles, float verticalFov)
	{
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		if (spectator)
			spectator.RelayViewSample(GetPlayerId(), position, angles, verticalFov);
	}

	void MS_ForwardViewSample(int targetPlayerId, vector position, vector angles, float verticalFov)
	{
		Rpc(MS_RpcDoViewSample, targetPlayerId, position, angles, verticalFov);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Owner)]
	protected void MS_RpcDoViewSample(int targetPlayerId, vector position, vector angles, float verticalFov)
	{
		MS_SpectatorComponent spectator = MS_SpectatorComponent.GetInstance();
		if (spectator)
			spectator.ReceiveViewSample(targetPlayerId, position, angles, verticalFov);
	}
}
