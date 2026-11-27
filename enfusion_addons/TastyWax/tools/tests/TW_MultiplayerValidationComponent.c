// Installed only in the disposable multiplayer validation addon. The dedicated
// server drives every stage. The first client performs the handheld actions
// through the production color request RPC; every client reports what it sees.

modded class TW_ColorSelectableSmokeGrenadeComponent
{
	static ref array<IEntity> TW_MP_Owners = {};

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		TW_MP_Owners.Insert(owner);
	}

	override protected void StartConfiguredSmoke()
	{
		super.StartConfiguredSmoke();
		if (TW_MultiplayerValidationComponent.TW_Instance)
			TW_MultiplayerValidationComponent.TW_Instance.OnSmokeStarted(GetOwner());
	}

	TW_ChromaticSmokeEmitterComponent TW_MPEmitter() { return m_SmokeEmitter; }
}

modded class TW_MortarSmokeCloudComponent
{
	static ref array<IEntity> TW_MP_Owners = {};
	protected float m_fTWMPPlaybackAge = -1;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		TW_MP_Owners.Insert(owner);
	}

	override protected void BeginPlayback()
	{
		bool started = m_bStarted;
		super.BeginPlayback();
		if (started || !m_bStarted)
			return;
		ChimeraWorld world = GetOwner().GetWorld();
		m_fTWMPPlaybackAge = Math.Max(0, world.GetServerTimestamp().DiffSeconds(m_StartedAt));
	}

	int TW_MPColor() { return m_iColor; }
	float TW_MPPlaybackAge() { return m_fTWMPPlaybackAge; }
	WorldTimestamp TW_MPStartedAt() { return m_StartedAt; }
	TW_ChromaticSmokeEmitterComponent TW_MPEmitter() { return m_Emitter; }
}

// Handheld flares and rounds can burn out before an observation, so every
// peer records each color it receives.
modded class TW_FlareEffectComponent
{
	static ref array<int> TW_MP_SeenColors = {};

	override protected void OnColorReady()
	{
		super.OnColorReady();
		if (m_iColor >= 0 && !TW_MP_SeenColors.Contains(m_iColor))
			TW_MP_SeenColors.Insert(m_iColor);
	}
}

// Presses an input action for the local player, as a held key would.
modded class SCR_CharacterControllerComponent
{
	static string TW_MP_HeldAction;

	override void OnPrepareControls(IEntity owner, ActionManager am, float dt, bool player)
	{
		if (player && !TW_MP_HeldAction.IsEmpty())
			am.SetActionValue(TW_MP_HeldAction, 1);
		super.OnPrepareControls(owner, am, dt, player);
	}
}

// The server counts spawned impacts; a client counts the flashes it plays and
// impacts that arrived too old to play.
modded class TW_MortarImpactLightComponent
{
	static int TW_MP_Count;
	static int TW_MP_ColorSum;
	static int TW_MP_Stale;
	protected bool m_bTWMPSeen;

	static void TW_MPReset()
	{
		TW_MP_Count = 0;
		TW_MP_ColorSum = 0;
		TW_MP_Stale = 0;
	}

	override protected void Configure(int color, bool useNativeEffects)
	{
		super.Configure(color, useNativeEffects);
		TW_MP_Count++;
		TW_MP_ColorSum += m_iColor;
	}

	override protected void PlayImpact()
	{
		bool played = m_bPlayed;
		super.PlayImpact();
		if (played || !m_bPlayed || !Replication.IsClient())
			return;
		TW_MP_Count++;
		TW_MP_ColorSum += m_iColor;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bConfigured && !m_bTWMPSeen && Replication.IsClient())
		{
			m_bTWMPSeen = true;
			ChimeraWorld world = owner.GetWorld();
			if (world.GetServerTimestamp().DiffSeconds(m_StartedAt) >= 1)
				TW_MP_Stale++;
		}
		super.EOnFrame(owner, timeSlice);
	}
}

[ComponentEditorProps(category: "TastyWax/Testing")]
class TW_MultiplayerValidationComponentClass : ScriptComponentClass {}

class TW_MultiplayerValidationComponent : ScriptComponent
{
	static TW_MultiplayerValidationComponent TW_Instance;

	protected static const int STAGE_WAIT_THROWER = 0;
	protected static const int STAGE_THROW_M18 = 1;
	protected static const int STAGE_FIRE_FLARE = 2;
	protected static const int STAGE_EFFECTS = 3;
	protected static const int STAGE_OBSERVE_EFFECTS = 4;
	protected static const int STAGE_THROW_RDG2 = 5;
	protected static const int STAGE_LATE_WINDOW = 6;
	protected static const int STAGE_OBSERVE_LATE = 7;
	protected static const int STAGE_HE_AFTER_JOIN = 8;
	protected static const int STAGE_OBSERVE_HE = 9;
	protected static const int STAGE_DONE = 10;
	// Runs first: a vanilla grenade through the same input path is the control
	// for any client fault seen after a TastyWax throw.
	protected static const int STAGE_THROW_VANILLA = 11;
	protected static const ResourceName VANILLA_RDG2 = "{77EAE5E07DC4678A}Prefabs/Weapons/Grenades/Smoke_RDG2.et";

	// RGB30 picks the thrower requests through the production RPC.
	protected static const int M18_RED = 0;
	protected static const int M18_GREEN = 30;
	protected static const int M18_BLUE = 12;
	protected static const int RDG2_RED = 30;
	protected static const int RDG2_GREEN = 6;
	protected static const int RDG2_BLUE = 24;
	protected static const int FLARE_RED = 30;
	protected static const int FLARE_GREEN = 18;
	protected static const int FLARE_BLUE = 0;
	protected static const int CLOUD_EARLY = 0xFF00C8;
	protected static const int CLOUD_LATE = 0xFFC800;
	protected static const int DROP_FLARE_EARLY = 0x2060FF;
	protected static const int DROP_FLARE_LATE = 0xFF2020;
	protected static const int ROUND_FLARE = 0x40FF40;
	protected static const int HE_SHELLS = 5;

	[RplProp()] protected int m_iStage;
	[RplProp()] protected int m_iThrowerId;
	[RplProp()] protected int m_iLateId;
	[RplProp()] protected int m_iImpactCount;
	[RplProp()] protected int m_iImpactColorSum;
	[RplProp()] protected float m_fCloudAgeAtJoin = -1;
	[RplProp()] protected bool m_bRdg2Started;
	[RplProp()] protected WorldTimestamp m_Rdg2StartedAt;

	protected float m_fStageStart;
	protected float m_fTick;
	protected float m_fThrowerSeenAt = -1;
	protected float m_fLateSpawnedAt = -1;
	protected bool m_bStagePassed;
	protected bool m_bReady;
	protected int m_iSeenStage = -1;
	protected int m_iChecks;
	protected int m_iFailed;
	protected int m_iRuntimeCase;

	protected string m_sUsePrefab;
	protected int m_iUseRed;
	protected int m_iUseGreen;
	protected int m_iUseBlue;
	protected IEntity m_UseItem;
	protected int m_iUseStep;
	protected int m_iStepTicks;
	protected int m_iUseRetries;
	protected IEntity m_VanillaGrenade;
	protected float m_fVanillaThrownAt = -1;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		TW_Instance = this;
		TW_ServerValidationComponent.Combined = true;
		owner.SetFlags(EntityFlags.ACTIVE);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (Replication.IsServer())
		{
			m_fTick += timeSlice;
			if (m_fTick < 0.5)
				return;
			m_fTick = 0;
			ServerTick();
			return;
		}
		if (m_iStage == m_iSeenStage)
			return;
		m_iSeenStage = m_iStage;
		OnClientStage(m_iStage);
	}

	void OnSmokeStarted(IEntity grenade)
	{
		if (m_iStage == STAGE_WAIT_THROWER) return;
		if (!PrefabContains(grenade, "TW_Smoke_RDG2"))
			return;
		ChimeraWorld world = GetOwner().GetWorld();
		if (Replication.IsServer())
		{
			m_bRdg2Started = true;
			m_Rdg2StartedAt = world.GetServerTimestamp();
			Replication.BumpMe();
			return;
		}
		float lag = -1;
		if (m_bRdg2Started)
			lag = world.GetServerTimestamp().DiffSeconds(m_Rdg2StartedAt);
		PrintFormat("TW_MP peer=client player=%1 event=rdg2_smoke_started seconds_after_server=%2", LocalPlayerId(), lag);
	}

	//------------------------------------------------------------------------------------------------
	// Server
	//------------------------------------------------------------------------------------------------

	protected void SetStage(int stage)
	{
		m_iStage = stage;
		m_fStageStart = GetOwner().GetWorld().GetWorldTime();
		m_bStagePassed = false;
		Replication.BumpMe();
		PrintFormat("TW_MP peer=server event=stage stage=%1", stage);
		if (stage == STAGE_THROW_VANILLA)
		{
			IEntity thrower = GetGame().GetPlayerManager().GetPlayerControlledEntity(m_iThrowerId);
			SCR_InventoryStorageManagerComponent inventory;
			if (thrower)
				inventory = SCR_InventoryStorageManagerComponent.Cast(thrower.FindComponent(SCR_InventoryStorageManagerComponent));
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			Math3D.MatrixIdentity4(params.Transform);
			if (thrower)
				params.Transform[3] = thrower.GetOrigin();
			m_VanillaGrenade = GetGame().SpawnEntityPrefab(Resource.Load(VANILLA_RDG2), GetOwner().GetWorld(), params);
			Check(inventory && m_VanillaGrenade && inventory.TryInsertItem(m_VanillaGrenade), "vanilla_rdg2_given", "");
		}
		else if (stage == STAGE_EFFECTS)
		{
			TW_MortarImpactLightComponent.TW_MPReset();
			DropSmoke("128 0 175", CLOUD_EARLY);
			DropFlare("110 0 150", DROP_FLARE_EARLY);
			LaunchRound("{C643000000000036}Prefabs/Weapons/Parts/TW_Ammo_Flare_RSP30.et", "128 10 150", ROUND_FLARE);
			StartLine();
		}
		else if (stage == STAGE_OBSERVE_EFFECTS)
		{
			Check(TW_FlareEffectComponent.TW_MP_SeenColors.Contains(ROUND_FLARE), "rsp30_round_flare_deployed", "");
		}
		else if (stage == STAGE_LATE_WINDOW)
		{
			DropSmoke("150 0 175", CLOUD_LATE);
			DropFlare("150 0 150", DROP_FLARE_LATE);
		}
		else if (stage == STAGE_OBSERVE_LATE)
		{
			Check(FindCloud(CLOUD_LATE) != null, "late_cloud_alive_on_server", "");
			Check(FindFlare(DROP_FLARE_LATE) != null, "late_flare_alive_on_server", "");
		}
		else if (stage == STAGE_HE_AFTER_JOIN)
		{
			TW_MortarImpactLightComponent.TW_MPReset();
			StartLine();
		}
		else if (stage == STAGE_DONE)
		{
			PrintFormat("TW_MP peer=server player=0 event=done checks=%1 failed=%2", m_iChecks, m_iFailed);
		}
	}

	protected void ServerTick()
	{
		float elapsed = (GetOwner().GetWorld().GetWorldTime() - m_fStageStart) / 1000;
		float now = GetOwner().GetWorld().GetWorldTime() / 1000;
		if (m_iStage == STAGE_WAIT_THROWER)
		{
			// Keep the native fixtures isolated: each owns particles and global
			// diagnostic counters until its cleanup has finished.
			if (TW_ServerValidationComponent.Cases.Count() != 4)
			{
				Abort("missing_server_runtime_cases");
				return;
			}
			if (m_iRuntimeCase < TW_ServerValidationComponent.Cases.Count())
			{
				TW_ServerValidationComponent runtimeCase = TW_ServerValidationComponent.Cases[m_iRuntimeCase];
				runtimeCase.StartValidation();
				if (runtimeCase.IsFinished())
				{
					Check(!runtimeCase.HasFailed(), runtimeCase.GetLabel(), "native_runtime");
					m_iRuntimeCase++;
					m_fStageStart = GetOwner().GetWorld().GetWorldTime();
				}
				return;
			}
			if (!m_bReady)
			{
				m_bReady = true;
				m_fStageStart = GetOwner().GetWorld().GetWorldTime();
				Print("TW_MP peer=server event=ready");
			}
			int thrower = FirstSpawnedPlayer(0);
			if (thrower > 0 && m_fThrowerSeenAt < 0)
			{
				m_fThrowerSeenAt = now;
				m_iThrowerId = thrower;
				Replication.BumpMe();
				Check(true, "thrower_spawned", "player=" + thrower);
			}
			if (m_fThrowerSeenAt >= 0 && now - m_fThrowerSeenAt >= 12)
				SetStage(STAGE_THROW_VANILLA);
			else if (elapsed > 300)
				Abort("no_player_spawned");
		}
		else if (m_iStage == STAGE_THROW_VANILLA)
		{
			if (m_fVanillaThrownAt < 0 && m_VanillaGrenade && !InThrowerInventory(m_VanillaGrenade))
				m_fVanillaThrownAt = now;
			bool settled = m_fVanillaThrownAt >= 0 && now - m_fVanillaThrownAt >= 10;
			if (settled || elapsed > 45)
			{
				Check(settled, "vanilla_rdg2_thrown", "");
				SetStage(STAGE_THROW_M18);
			}
		}
		else if (m_iStage == STAGE_THROW_M18)
		{
			AwaitThrow("TW_Smoke_M18", M18_RED, M18_GREEN, M18_BLUE, "m18_thrown_with_requested_color", elapsed, STAGE_FIRE_FLARE);
		}
		else if (m_iStage == STAGE_FIRE_FLARE)
		{
			bool fired = TW_FlareEffectComponent.TW_MP_SeenColors.Contains(PackedRGB30(FLARE_RED, FLARE_GREEN, FLARE_BLUE));
			if (fired || elapsed > 35)
			{
				Check(fired, "m127a1_fired_with_requested_color", "");
				SetStage(STAGE_EFFECTS);
			}
		}
		else if (m_iStage == STAGE_EFFECTS)
		{
			if (elapsed > 22)
				PublishImpacts(STAGE_OBSERVE_EFFECTS);
		}
		else if (m_iStage == STAGE_OBSERVE_EFFECTS)
		{
			if (elapsed > 8)
				SetStage(STAGE_THROW_RDG2);
		}
		else if (m_iStage == STAGE_THROW_RDG2)
		{
			AwaitThrow("TW_Smoke_RDG2", RDG2_RED, RDG2_GREEN, RDG2_BLUE, "rdg2_thrown_with_requested_color", elapsed, STAGE_LATE_WINDOW);
		}
		else if (m_iStage == STAGE_LATE_WINDOW)
		{
			// Open the window once the late cloud has aged, so the late client
			// joins after the grenade, cloud and flare are already running.
			IEntity lateCloud = FindCloud(CLOUD_LATE);
			if (!m_bStagePassed && lateCloud)
			{
				TW_MortarSmokeCloudComponent lateComponent = TW_MortarSmokeCloudComponent.Cast(lateCloud.FindComponent(TW_MortarSmokeCloudComponent));
				ChimeraWorld lateWorld = GetOwner().GetWorld();
				if (lateWorld.GetServerTimestamp().DiffSeconds(lateComponent.TW_MPStartedAt()) >= 3)
				{
					m_bStagePassed = true;
					Print("TW_MP peer=server event=late_join_window");
				}
			}
			if (m_fCloudAgeAtJoin < 0 && JoinedPlayer(m_iThrowerId) > 0)
			{
				// The late player is listed once connected, before its world loads.
				IEntity cloud = FindCloud(CLOUD_LATE);
				m_fCloudAgeAtJoin = 0;
				if (cloud)
				{
					TW_MortarSmokeCloudComponent component = TW_MortarSmokeCloudComponent.Cast(cloud.FindComponent(TW_MortarSmokeCloudComponent));
					ChimeraWorld world = GetOwner().GetWorld();
					m_fCloudAgeAtJoin = world.GetServerTimestamp().DiffSeconds(component.TW_MPStartedAt());
				}
				Replication.BumpMe();
				Check(m_fCloudAgeAtJoin >= 3, "late_player_joined_after_effects", "cloud_age=" + m_fCloudAgeAtJoin);
			}
			int late = FirstSpawnedPlayer(m_iThrowerId);
			if (late > 0 && m_fLateSpawnedAt < 0)
			{
				m_fLateSpawnedAt = now;
				m_iLateId = late;
				Replication.BumpMe();
			}
			if (m_fLateSpawnedAt >= 0 && now - m_fLateSpawnedAt >= 6)
				SetStage(STAGE_OBSERVE_LATE);
			else if (elapsed > 300)
				Abort("late_player_never_spawned");
		}
		else if (m_iStage == STAGE_OBSERVE_LATE)
		{
			if (elapsed > 8)
				SetStage(STAGE_HE_AFTER_JOIN);
		}
		else if (m_iStage == STAGE_HE_AFTER_JOIN)
		{
			if (elapsed > 22)
				PublishImpacts(STAGE_OBSERVE_HE);
		}
		else if (m_iStage == STAGE_OBSERVE_HE)
		{
			if (elapsed > 8)
				SetStage(STAGE_DONE);
		}
	}

	protected void AwaitThrow(string prefab, int red, int green, int blue, string label, float elapsed, int next)
	{
		bool thrown = FindThrown(prefab, red, green, blue) != null;
		if (!thrown && elapsed <= 45)
			return;
		Check(thrown, label, "");
		SetStage(next);
	}

	protected void PublishImpacts(int next)
	{
		m_iImpactCount = TW_MortarImpactLightComponent.TW_MP_Count;
		m_iImpactColorSum = TW_MortarImpactLightComponent.TW_MP_ColorSum;
		Check(m_iImpactCount == HE_SHELLS, "he_impacts_spawned", "count=" + m_iImpactCount);
		SetStage(next);
	}

	protected void Abort(string reason)
	{
		Check(false, "aborted", reason);
		SetStage(STAGE_DONE);
	}

	protected int FirstSpawnedPlayer(int exclude)
	{
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int player : players)
			if (player != exclude && GetGame().GetPlayerManager().GetPlayerControlledEntity(player))
				return player;
		return 0;
	}

	protected int JoinedPlayer(int exclude)
	{
		array<int> players = {};
		GetGame().GetPlayerManager().GetPlayers(players);
		foreach (int player : players)
			if (player != exclude)
				return player;
		return 0;
	}

	// A started grenade with the requested color that has left the thrower's inventory.
	protected IEntity FindThrown(string prefab, int red, int green, int blue)
	{
		IEntity grenade = FindGrenade(prefab, red, green, blue);
		if (!grenade || InThrowerInventory(grenade))
			return null;
		return grenade;
	}

	protected bool InThrowerInventory(IEntity item)
	{
		IEntity thrower = GetGame().GetPlayerManager().GetPlayerControlledEntity(m_iThrowerId);
		SCR_InventoryStorageManagerComponent inventory;
		if (thrower)
			inventory = SCR_InventoryStorageManagerComponent.Cast(thrower.FindComponent(SCR_InventoryStorageManagerComponent));
		return inventory && inventory.Contains(item);
	}

	protected void DropSmoke(vector position, int color)
	{
		position[1] = SCR_TerrainHelper.GetTerrainY(position, GetOwner().GetWorld());
		TW_MortarSmokeDropComponent drop = TW_MortarSmokeDropComponent.Drop(position, (color >> 16) & 255, (color >> 8) & 255, color & 255, 0);
		Check(drop != null, "smoke_drop_fired", "color=" + color);
	}

	protected void DropFlare(vector position, int color)
	{
		position[1] = SCR_TerrainHelper.GetTerrainY(position, GetOwner().GetWorld());
		TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Drop(position, (color >> 16) & 255, (color >> 8) & 255, color & 255);
		Check(drop != null, "flare_drop_fired", "color=" + color);
	}

	protected void LaunchRound(ResourceName prefab, vector position, int color)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity round = GetGame().SpawnEntityPrefab(Resource.Load(prefab), GetOwner().GetWorld(), params);
		TW_FlareProjectileColorComponent selected;
		if (round)
			selected = TW_FlareProjectileColorComponent.Cast(round.FindComponent(TW_FlareProjectileColorComponent));
		Check(selected && selected.ConfigureColor(color), "round_launched", "");
		if (!selected)
			return;
		ProjectileMoveComponent move = ProjectileMoveComponent.Cast(round.FindComponent(ProjectileMoveComponent));
		move.Launch(vector.Up, vector.Zero, 1, round, null, null, null, null);
	}

	protected void StartLine()
	{
		IEntity line = GetOwner().GetWorld().FindEntityByName("TW_MPLine");
		TW_MortarLineComponent pattern;
		if (line)
			pattern = TW_MortarLineComponent.Cast(line.FindComponent(TW_MortarLineComponent));
		Check(pattern && pattern.Start(), "he_line_started", "");
	}

	//------------------------------------------------------------------------------------------------
	// Client
	//------------------------------------------------------------------------------------------------

	protected void OnClientStage(int stage)
	{
		bool thrower = LocalPlayerId() == m_iThrowerId;
		if (thrower && stage == STAGE_THROW_VANILLA)
			BeginUse("Grenades/Smoke_RDG2", -1, -1, -1);
		else if (thrower && stage == STAGE_THROW_M18)
			BeginUse("TW_Smoke_M18", M18_RED, M18_GREEN, M18_BLUE);
		else if (thrower && stage == STAGE_THROW_RDG2)
			BeginUse("TW_Smoke_RDG2", RDG2_RED, RDG2_GREEN, RDG2_BLUE);
		else if (stage == STAGE_FIRE_FLARE)
		{
			GetGame().GetCallqueue().CallLater(CheckGrenade, 500, false,
				"m18_smoke", "TW_Smoke_M18", M18_RED, M18_GREEN, M18_BLUE, 20);
			if (thrower)
				BeginUse("TW_Flare_M127A1", FLARE_RED, FLARE_GREEN, FLARE_BLUE);
		}
		else if (stage == STAGE_EFFECTS || stage == STAGE_HE_AFTER_JOIN)
			TW_MortarImpactLightComponent.TW_MPReset();
		else if (stage == STAGE_OBSERVE_EFFECTS)
			GetGame().GetCallqueue().CallLater(ObserveEffects, 1500, false);
		else if (stage == STAGE_OBSERVE_LATE)
			GetGame().GetCallqueue().CallLater(ObserveLate, 1500, false);
		else if (stage == STAGE_OBSERVE_HE)
			GetGame().GetCallqueue().CallLater(ObserveImpacts, 1500, false);
		else if (stage == STAGE_DONE)
			PrintFormat("TW_MP peer=client player=%1 event=done checks=%2 failed=%3", LocalPlayerId(), m_iChecks, m_iFailed);
	}

	protected void ObserveEffects()
	{
		Check(TW_FlareEffectComponent.TW_MP_SeenColors.Contains(PackedRGB30(FLARE_RED, FLARE_GREEN, FLARE_BLUE)), "m127a1_flare_color_received", "");
		Check(TW_FlareEffectComponent.TW_MP_SeenColors.Contains(ROUND_FLARE), "rsp30_round_flare_color_received", "");
		CheckFlare("drop_flare_early", DROP_FLARE_EARLY);
		CheckCloud("cloud_early", CLOUD_EARLY, false);
		ObserveImpacts();
	}

	protected void ObserveLate()
	{
		bool late = LocalPlayerId() == m_iLateId;
		CheckGrenade("rdg2_smoke", "TW_Smoke_RDG2", RDG2_RED, RDG2_GREEN, RDG2_BLUE);
		CheckFlare("drop_flare_late", DROP_FLARE_LATE);
		CheckCloud("cloud_late", CLOUD_LATE, late);
		if (late)
		{
			string detail = string.Format("flashes=%1 stale=%2", TW_MortarImpactLightComponent.TW_MP_Count, TW_MortarImpactLightComponent.TW_MP_Stale);
			Check(TW_MortarImpactLightComponent.TW_MP_Count == 0 && TW_MortarImpactLightComponent.TW_MP_Stale == 0, "no_replayed_impacts", detail);
		}
	}

	protected void ObserveImpacts()
	{
		int flashes = TW_MortarImpactLightComponent.TW_MP_Count;
		int colors = TW_MortarImpactLightComponent.TW_MP_ColorSum;
		string detail = string.Format("flashes=%1 server=%2 stale=%3", flashes, m_iImpactCount, TW_MortarImpactLightComponent.TW_MP_Stale);
		Check(m_iImpactCount > 0 && flashes == m_iImpactCount && colors == m_iImpactColorSum, "he_flashes_match_server", detail);
	}

	protected void CheckGrenade(string label, string prefab, int red, int green, int blue, int samples = 1)
	{
		IEntity grenade = FindGrenade(prefab, red, green, blue);
		TW_ColorSelectableSmokeGrenadeComponent picker;
		if (grenade)
			picker = TW_ColorSelectableSmokeGrenadeComponent.Cast(grenade.FindComponent(TW_ColorSelectableSmokeGrenadeComponent));
		TW_ChromaticSmokeEmitterComponent emitter;
		if (picker)
			emitter = picker.TW_MPEmitter();
		int particles = CountParticles(emitter);
		bool emitting = emitter && emitter.IsEmissionRequested();
		bool visible = emitting && particles > 0;
		if (!visible && samples > 1)
		{
			GetGame().GetCallqueue().CallLater(CheckGrenade, 500, false, label, prefab, red, green, blue, samples - 1);
			return;
		}
		Check(visible, label, string.Format("found=%1 emitting=%2 particles=%3", grenade != null, emitting, particles));
	}

	protected void CheckFlare(string label, int color)
	{
		IEntity owner = FindFlare(color);
		TW_FlareEffectComponent flare;
		if (owner)
			flare = TW_FlareEffectComponent.Cast(owner.FindComponent(TW_FlareEffectComponent));
		bool lit = flare && flare.IsOn() && flare.TW_LightCount() == 1;
		Check(lit, label, string.Format("found=%1 lit=%2", owner != null, lit));
	}

	// A late client must resume the cloud at the server's age, not restart it.
	protected void CheckCloud(string label, int color, bool late)
	{
		IEntity cloud = FindCloud(color);
		TW_MortarSmokeCloudComponent component;
		if (cloud)
			component = TW_MortarSmokeCloudComponent.Cast(cloud.FindComponent(TW_MortarSmokeCloudComponent));
		TW_ChromaticSmokeEmitterComponent emitter;
		float age = -1;
		if (component)
		{
			emitter = component.TW_MPEmitter();
			age = component.TW_MPPlaybackAge();
		}
		int particles = CountParticles(emitter);
		bool emitting = emitter && emitter.IsEmissionRequested();
		bool aged = age >= 0 && age < 3;
		if (late)
			aged = m_fCloudAgeAtJoin >= 3 && age >= m_fCloudAgeAtJoin - 1;
		string detail = string.Format("found=%1 emitting=%2 particles=%3 playback_age=%4 age_at_join=%5", cloud != null, emitting, particles, age, m_fCloudAgeAtJoin);
		Check(emitting && particles > 0 && aged, label, detail);
	}

	protected void BeginUse(string prefab, int red, int green, int blue)
	{
		m_sUsePrefab = prefab;
		m_iUseRed = red;
		m_iUseGreen = green;
		m_iUseBlue = blue;
		m_UseItem = null;
		m_iUseStep = 0;
		m_iStepTicks = 0;
		m_iUseRetries = 0;
		GetGame().GetCallqueue().Remove(StepUse);
		GetGame().GetCallqueue().CallLater(StepUse, 250, true);
	}

	// Equip from the backpack, request the color, then hold and release fire to
	// throw the grenade or launch the flare.
	protected void StepUse()
	{
		m_iStepTicks++;
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		SCR_CharacterControllerComponent controller;
		if (character)
			controller = SCR_CharacterControllerComponent.Cast(character.GetCharacterController());
		if (!controller)
		{
			if (m_iStepTicks > 40)
				EndUse(false, "no_character");
			return;
		}

		if (m_iUseStep == 0)
		{
			SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(character.FindComponent(SCR_InventoryStorageManagerComponent));
			array<IEntity> items = {};
			if (inventory)
				inventory.GetItems(items);
			foreach (IEntity item : items)
			{
				// A negative red channel selects a vanilla item with no color picker.
				TW_ColorSelectableWeaponComponent candidate = Selection(item);
				bool usable = !candidate && m_iUseRed < 0;
				if (candidate && m_iUseRed >= 0)
					usable = !candidate.IsColorLocked();
				if (usable && PrefabContains(item, m_sUsePrefab))
				{
					m_UseItem = item;
					break;
				}
			}
			// A server-given item may still be replicating into the inventory.
			if (!m_UseItem)
			{
				if (m_iStepTicks > 20)
					EndUse(false, "item_not_in_inventory");
				return;
			}
			inventory.EquipWeapon(m_UseItem, null, false);
			NextStep("equip");
			return;
		}

		if (!m_UseItem)
		{
			EndUse(false, "item_lost_at_step_" + m_iUseStep);
			return;
		}
		TW_ColorSelectableWeaponComponent selection = Selection(m_UseItem);

		if (m_iUseStep == 1)
		{
			if (IsHeld(controller, m_UseItem) && !selection)
			{
				m_iUseStep++;
				NextStep("no_color_picker");
			}
			else if (IsHeld(controller, m_UseItem))
			{
				SCR_PlayerFactionAffiliationComponent affiliation = SCR_PlayerFactionAffiliationComponent.Cast(GetGame().GetPlayerController().FindComponent(SCR_PlayerFactionAffiliationComponent));
				RplComponent replication = RplComponent.Cast(m_UseItem.FindComponent(RplComponent));
				affiliation.TW_RequestSelectableWeaponColor(replication.Id(), m_iUseRed, m_iUseGreen, m_iUseBlue);
				NextStep("request_color");
			}
			else if (m_iStepTicks > 60)
			{
				EndUse(false, "not_equipped");
			}
			else if (m_iStepTicks % 8 == 4)
			{
				controller.TryEquipRightHandItem(m_UseItem, EEquipItemType.EEquipTypeWeapon, false);
			}
			return;
		}

		if (m_iUseStep == 2)
		{
			int red, green, blue;
			selection.GetQuantizedColor(red, green, blue);
			if (red == m_iUseRed && green == m_iUseGreen && blue == m_iUseBlue)
				NextStep("color_committed");
			else if (m_iStepTicks > 32)
				EndUse(false, "color_not_committed");
			return;
		}

		// Let the equip animation finish before pressing fire.
		if (m_iUseStep == 3)
		{
			if (m_iStepTicks < 8)
				return;
			// The same mouse button throws a held grenade and fires a held flare.
			SCR_CharacterControllerComponent.TW_MP_HeldAction = "CharacterFire";
			if (m_sUsePrefab.Contains("Smoke"))
				SCR_CharacterControllerComponent.TW_MP_HeldAction = "CharacterThrowGrenade";
			NextStep("fire_held");
			return;
		}

		if (m_iUseStep == 4)
		{
			if (m_iStepTicks < 6)
				return;
			SCR_CharacterControllerComponent.TW_MP_HeldAction = "";
			NextStep("fire_released");
			return;
		}

		// A grenade still in hand was not thrown; press again.
		if (m_iStepTicks < 8)
			return;
		if (!m_sUsePrefab.Contains("Smoke") || !IsHeld(controller, m_UseItem))
		{
			EndUse(true, "used");
			return;
		}
		if (m_iUseRetries >= 2)
		{
			EndUse(false, "still_held_after_retries");
			return;
		}
		m_iUseRetries++;
		m_iUseStep = 2;
		NextStep("retry");
	}

	protected void NextStep(string name)
	{
		m_iUseStep++;
		m_iStepTicks = 0;
		PrintFormat("TW_MP peer=client player=%1 action=%2 step=%3", LocalPlayerId(), m_sUsePrefab, name);
	}

	protected void EndUse(bool success, string reason)
	{
		GetGame().GetCallqueue().Remove(StepUse);
		SCR_CharacterControllerComponent.TW_MP_HeldAction = "";
		Check(success, "use_" + m_sUsePrefab, reason);
	}

	protected bool IsHeld(SCR_CharacterControllerComponent controller, IEntity item)
	{
		BaseWeaponComponent current = SCR_WeaponLib.GetCurrentWeaponComponent(controller.GetWeaponManagerComponent());
		return current && current.GetOwner() == item;
	}

	//------------------------------------------------------------------------------------------------
	// Shared
	//------------------------------------------------------------------------------------------------

	protected IEntity FindGrenade(string prefab, int red, int green, int blue)
	{
		foreach (IEntity owner : TW_ColorSelectableSmokeGrenadeComponent.TW_MP_Owners)
		{
			if (!owner || !PrefabContains(owner, prefab))
				continue;
			TW_ColorSelectableSmokeGrenadeComponent picker = TW_ColorSelectableSmokeGrenadeComponent.Cast(owner.FindComponent(TW_ColorSelectableSmokeGrenadeComponent));
			int r, g, b;
			picker.GetQuantizedColor(r, g, b);
			if (picker.HasSmokeStarted() && r == red && g == green && b == blue)
				return owner;
		}
		return null;
	}

	protected IEntity FindFlare(int color)
	{
		foreach (IEntity owner : TW_FlareEffectComponent.TW_Instances)
		{
			if (!owner)
				continue;
			TW_FlareEffectComponent flare = TW_FlareEffectComponent.Cast(owner.FindComponent(TW_FlareEffectComponent));
			if (flare && flare.GetPackedColor() == color)
				return owner;
		}
		return null;
	}

	protected IEntity FindCloud(int color)
	{
		foreach (IEntity owner : TW_MortarSmokeCloudComponent.TW_MP_Owners)
		{
			if (!owner)
				continue;
			TW_MortarSmokeCloudComponent cloud = TW_MortarSmokeCloudComponent.Cast(owner.FindComponent(TW_MortarSmokeCloudComponent));
			if (cloud && cloud.TW_MPColor() == color)
				return owner;
		}
		return null;
	}

	protected int CountParticles(TW_ChromaticSmokeEmitterComponent emitter)
	{
		if (!emitter)
			return 0;
		array<ParticleEffectEntity> effects = {};
		emitter.GetActiveEffects(effects);
		int particles;
		foreach (ParticleEffectEntity effect : effects)
			if (effect && effect.GetParticles())
				particles += effect.GetParticles().GetNumParticles();
		return particles;
	}

	protected TW_ColorSelectableWeaponComponent Selection(IEntity item)
	{
		if (!item)
			return null;
		return TW_ColorSelectableWeaponComponent.Cast(item.FindComponent(TW_ColorSelectableWeaponComponent));
	}

	protected bool PrefabContains(IEntity entity, string fragment)
	{
		EntityPrefabData prefab = entity.GetPrefabData();
		return prefab && prefab.GetPrefabName().Contains(fragment);
	}

	protected int PackedRGB30(int red, int green, int blue)
	{
		return (TW_SmokeColorMath.ResolveRGB255Channel(red) << 16)
			| (TW_SmokeColorMath.ResolveRGB255Channel(green) << 8)
			| TW_SmokeColorMath.ResolveRGB255Channel(blue);
	}

	protected int LocalPlayerId()
	{
		PlayerController controller = GetGame().GetPlayerController();
		if (!controller)
			return 0;
		return controller.GetPlayerId();
	}

	protected void Check(bool condition, string label, string detail)
	{
		m_iChecks++;
		string peer = "client";
		if (Replication.IsServer())
			peer = "server";
		if (condition)
		{
			PrintFormat("TW_MP peer=%1 player=%2 check=%3 result=PASS %4", peer, LocalPlayerId(), label, detail);
			return;
		}
		m_iFailed++;
		PrintFormat("TW_MP peer=%1 player=%2 check=%3 result=FAIL %4", peer, LocalPlayerId(), label, detail, level: LogLevel.ERROR);
	}
}
