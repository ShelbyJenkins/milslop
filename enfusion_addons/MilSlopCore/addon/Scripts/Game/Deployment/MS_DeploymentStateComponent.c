// Shared admission and presentation state. The warm-up service and active mode
// publish phases; the host publishes terminal failures.
[ComponentEditorProps(category: "GameScripted/Mil Slop")]
class MS_DeploymentStateComponentClass : SCR_BaseGameModeComponentClass {}

class MS_DeploymentStateComponent : SCR_BaseGameModeComponent
{
	protected static const ResourceName START_COUNTDOWN_SOUND = "{8A92BC566234330F}Sounds/UI/MS_RaceStart.acp";

	[RplProp()] protected int m_iSequence;
	[RplProp()] protected int m_iPhase;
	[RplProp()] protected float m_fEndsAt;
	[RplProp()] protected string m_sArena;
	[RplProp()] protected string m_sOverride;
	[RplProp()] protected int m_iLoadingScreenSequence;
	[RplProp()] protected ResourceName m_rMatchupLoadingScreenImage;
	[RplProp()] protected ResourceName m_rServerJoinImage;
	[RplProp()] protected bool m_bServerJoinImagePicked;
	protected bool m_bKeepServerJoinImage;
	[RplProp()] protected float m_fLoadingScreenFadeSeconds;
	[RplProp()] protected float m_fLoadingScreenMinimumSeconds;
	[RplProp()] protected int m_iCompletedSequence = -1;
	[RplProp()] protected ResourceName m_rPostMatchImage;
	protected int m_iRespawnDelay;
	protected int m_iRespawnBatchWindow;
	[RplProp()] protected string m_sFailure;
	protected MS_BotSpawnProviderComponent m_Bots;
	protected ref MS_DeploymentPolicy m_Policy;
	ref MS_FFARiflemanKits m_RiflemanKits = new MS_FFARiflemanKits();
	protected bool m_bFreeForAllPool;
	[RplProp()] protected bool m_bRetiring;
	[RplProp()] protected ref array<int> m_aWaitingPlayers = {};
	[RplProp(onRplName: "EnableCountdownAudioUpdates")] protected int m_iAudibleCountdownSeconds;
	[RplProp()] protected vector m_vCountdownAudioPosition;
	protected int m_iCountdownAudioSequence;
	protected float m_fCountdownAudioDeadline;
	protected int m_iLastCountdownSecond;

	static MS_DeploymentStateComponent GetInstance()
	{
		if (!GetGame() || !GetGame().GetGameMode()) return null;
		return MS_DeploymentStateComponent.Cast(GetGame().GetGameMode().FindComponent(MS_DeploymentStateComponent));
	}

	void Publish(int sequence, int phase, float endsAt, string arena, string overrideKey,
		bool retiring = false, int startCountdownSeconds = 0, vector countdownAudioPosition = vector.Zero)
	{
		if (m_iSequence != sequence)
		{
			m_aWaitingPlayers.Clear();
			m_RiflemanKits.ResetMatch();
		}
		if (phase == MS_EMatchPhase.MS_MATCH_PHASE_COMPLETE && sequence != m_iCompletedSequence)
		{
			m_iCompletedSequence = sequence;
			m_rPostMatchImage = "";
			array<MS_WorldRootEntity> roots = {};
			if (MS_WorldRootEntity.CollectRegisteredRoots(GetOwner().GetWorld(), roots) == 1)
				m_rPostMatchImage = PickImage(roots[0].GetPostMatchImages());
		}
		m_iSequence = sequence;
		m_iPhase = phase;
		m_fEndsAt = endsAt;
		m_sArena = arena;
		m_sOverride = overrideKey;
		m_bRetiring = retiring;
		if (startCountdownSeconds < 4) startCountdownSeconds = 0;
		bool audioChanged = m_iAudibleCountdownSeconds != startCountdownSeconds;
		m_iAudibleCountdownSeconds = startCountdownSeconds;
		// The go sound plays from the countdown's position after the live phase clears its seconds.
		if (startCountdownSeconds > 0) m_vCountdownAudioPosition = countdownAudioPosition;
		Replication.BumpMe();
		if (audioChanged) EnableCountdownAudioUpdates();
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.Cast(GetOwner().FindComponent(SL_TeamSelectionComponent));
		if (Replication.IsServer() && teams)
			teams.GetOnConnectorIdentityChanged().Insert(m_RiflemanKits.OnIdentityChanged);
		if (m_iAudibleCountdownSeconds > 0) EnableCountdownAudioUpdates();
		array<MS_WorldRootEntity> roots = {};
		if (Replication.IsServer() && MS_WorldRootEntity.CollectRegisteredRoots(GetOwner().GetWorld(), roots) == 1)
		{
			// Joining clients show the first round's image while the host prepares it, including after a scenario reload.
			m_rServerJoinImage = PickImage(roots[0].GetServerJoinImages());
			m_bServerJoinImagePicked = true;
			m_bKeepServerJoinImage = true;
			Replication.BumpMe();
		}
	}

	override void OnGameEnd()
	{
		SL_TeamSelectionComponent teams = SL_TeamSelectionComponent.Cast(GetOwner().FindComponent(SL_TeamSelectionComponent));
		if (Replication.IsServer() && teams)
			teams.GetOnConnectorIdentityChanged().Remove(m_RiflemanKits.OnIdentityChanged);
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		m_iLastCountdownSecond = 0;
		super.OnGameEnd();
	}

	protected void EnableCountdownAudioUpdates()
	{
		// Read the phase and deadline on the next frame, after replication applies them.
		if (!System.IsConsoleApp())
			SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		bool hostFailed = HasHostFailed();
		if (m_iAudibleCountdownSeconds == 0 || hostFailed)
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			if (!hostFailed && m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE
				&& m_iCountdownAudioSequence == m_iSequence && m_iLastCountdownSecond > 0
				&& GetGame().GetPlayerController())
				PlayStartCountdownSound("SOUND_MS_RACE_GO");
			m_iLastCountdownSecond = 0;
			return;
		}

		if (m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_STARTING) return;
		float now = GetSynchronizedTimeSeconds();
		if (now < 0) return;
		int seconds = Math.Min(m_iAudibleCountdownSeconds, Math.Ceil(m_fEndsAt - now));
		if (seconds <= 0) return;
		if (m_iCountdownAudioSequence == m_iSequence && m_fCountdownAudioDeadline == m_fEndsAt
			&& m_iLastCountdownSecond > 0 && seconds >= m_iLastCountdownSecond) return;
		if (!GetGame().GetPlayerController()) return;

		m_iCountdownAudioSequence = m_iSequence;
		m_fCountdownAudioDeadline = m_fEndsAt;
		m_iLastCountdownSecond = seconds;
		if (seconds > 3)
			PlayStartCountdownSound("SOUND_MS_RACE_TICK");
		else
			PlayStartCountdownSound("SOUND_MS_RACE_COUNTDOWN");
	}

	protected void PlayStartCountdownSound(string eventName)
	{
		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = m_vCountdownAudioPosition;
		AudioSystem.PlayEvent(START_COUNTDOWN_SOUND, eventName, transform);
	}

	void ConfigureGameplay(MS_BotSpawnProviderComponent bots, int respawnDelay, int batchWindow, MS_DeploymentPolicy policy = null)
	{
		m_Bots = bots;
		m_Policy = policy;
		MS_VoroSpawnAdapterComponent placement = MS_VoroSpawnAdapterComponent.Cast(GetOwner().FindComponent(MS_VoroSpawnAdapterComponent));
		if (placement) placement.SetBotProvider(bots);
		m_iRespawnDelay = respawnDelay;
		m_iRespawnBatchWindow = batchWindow;

		Replication.BumpMe();
	}

	MS_EPlayerAdmission GetPlayerAdmission(int playerId, MS_EPlayerEntry entry)
	{
		if (HasHostFailed() || m_bRetiring) return MS_EPlayerAdmission.DEFER;
		if (ShouldUseWarmupDeployment()) return MS_EPlayerAdmission.ENTER;
		if (m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_STARTING
			&& m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_LIVE) return MS_EPlayerAdmission.DEFER;
		if (!m_Policy) return MS_EPlayerAdmission.DEFER;
		MS_EPlayerAdmission admission = m_Policy.GetPlayerAdmission(playerId, entry);
		if (admission == MS_EPlayerAdmission.RESPAWN && IsWaitingForNextMatch(playerId)) return MS_EPlayerAdmission.WAIT_FOR_NEXT_MATCH;
		return admission;
	}

	// A respawn delay that would end after the match clock leaves no time to play.
	bool HasTimeToRespawn() { return m_fEndsAt <= 0 || GetSynchronizedTimeSeconds() + m_iRespawnDelay < m_fEndsAt; }

	bool HandlePlayerEntry(int playerId, MS_EPlayerEntry entry)
	{
		if (HasHostFailed() || m_bRetiring || m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_LIVE) return false;
		if (m_Bots && m_Bots.TryReclaimPlayerStandIn(playerId)) return true;
		return m_Policy && m_Policy.HandlePlayerEntry(playerId, entry);
	}

	bool CanSpawnPlayer(int playerId, MS_EPlayerEntry entry)
	{
		MS_EPlayerAdmission admission = GetPlayerAdmission(playerId, entry);
		return admission == MS_EPlayerAdmission.ENTER || admission == MS_EPlayerAdmission.RESPAWN;
	}

	bool HandlePlayerDisconnect(int playerId)
	{
		if (HasHostFailed() || m_bRetiring || m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_LIVE) return false;
		if (m_Bots && m_Bots.ReplaceDisconnectedPlayer(playerId)) return true;
		return m_Policy && m_Policy.HandlePlayerDisconnect(playerId);
	}

	bool IsWaitingForNextMatch(int playerId) { return m_aWaitingPlayers.Contains(playerId); }

	void SetWaitingForNextMatch(int playerId, bool waiting)
	{
		if (!Replication.IsServer() || IsWaitingForNextMatch(playerId) == waiting) return;
		if (waiting) m_aWaitingPlayers.Insert(playerId);
		else m_aWaitingPlayers.RemoveItem(playerId);
		Replication.BumpMe();
	}

	bool UsesIndividualSpawns() { return m_Policy && m_Policy.UsesIndividualSpawns(); }
	void SetFreeForAllPool(bool freeForAll) { m_bFreeForAllPool = freeForAll; }

	bool UsesPersonalRadios()
	{
		return (IsReady() && ShouldUseWarmupDeployment()) || (m_bFreeForAllPool && IsCombatDeployment());
	}

	override bool PreparePlayerEntity_S(SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnHandlerComponent handlerComponent, SCR_SpawnData data, IEntity entity)
	{
		if (!super.PreparePlayerEntity_S(requestComponent, handlerComponent, data, entity))
			return false;
		if (entity && !m_bFreeForAllPool && IsCombatDeployment())
		{
			SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(entity.FindComponent(SCR_InventoryStorageManagerComponent));
			if (inventory)
				inventory.MS_IssueFactionRadio_S();
		}
		return true;
	}

	protected bool IsCombatDeployment()
	{
		return !m_bRetiring && IsReady() && (ShouldUseRoundStartDeployment() || m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_LIVE);
	}

	protected static ResourceName PickImage(array<ResourceName> images)
	{
		if (!images || images.IsEmpty()) return "";
		return images.GetRandomElement();
	}

	void ConfigureLoadingScreen(int sequence, ResourceName matchupImage, MS_WorldRootEntity root)
	{
		m_iLoadingScreenSequence = sequence;
		m_rMatchupLoadingScreenImage = matchupImage;
		if (!m_bKeepServerJoinImage) m_rServerJoinImage = PickImage(root.GetServerJoinImages());
		m_bKeepServerJoinImage = false;
		m_fLoadingScreenFadeSeconds = root.GetLoadingScreenFadeSeconds();
		m_fLoadingScreenMinimumSeconds = root.GetLoadingScreenMinimumSeconds();
		Replication.BumpMe();
	}

	float GetLoadingScreenFadeSeconds() { return m_fLoadingScreenFadeSeconds; }
	float GetLoadingScreenMinimumSeconds() { return m_fLoadingScreenMinimumSeconds; }

	bool TryGetLoadingImage(bool matchArt, out ResourceName image)
	{
		image = m_rServerJoinImage;
		if (!IsInitialized()) return !matchArt && m_bServerJoinImagePicked;
		if (m_iLoadingScreenSequence != m_iSequence) return false;
		if (matchArt && !m_rMatchupLoadingScreenImage.IsEmpty()) image = m_rMatchupLoadingScreenImage;
		return true;
	}

	ResourceName GetPostMatchImage(int sequence)
	{
		if (sequence != m_iCompletedSequence) return "";
		return m_rPostMatchImage;
	}

	MS_BotSpawnProviderComponent GetBotProvider() { return m_Bots; }

	ResourceName GetBotRiflemanKit(string botKey)
	{
		string identity;
		if (m_Bots && m_Bots.IsPlayerStandIn(botKey, identity))
			return m_RiflemanKits.Resolve("player:" + identity);
		return m_RiflemanKits.Resolve("bot:" + botKey);
	}
	bool IsInitialized() { return m_iPhase != MS_EMatchPhase.MS_MATCH_PHASE_INVALID; }
	bool IsReady() { return m_sFailure.IsEmpty(); }
	bool HasHostFailed() { return !m_sFailure.IsEmpty(); }
	string GetHostFailureReason() { return m_sFailure; }
	void FailHost(string reason)
	{
		if (!Replication.IsServer() || HasHostFailed()) return;
		if (reason.IsEmpty()) reason = "host stopped without a failure reason";
		m_sFailure = reason;
		Replication.BumpMe();
	}
	string GetConfigSource() { return "host"; }
	string GetConfigId() { return m_sArena; }
	int GetRespawnDelaySeconds() { return m_iRespawnDelay; }
	int GetRespawnBatchWindowMs() { return m_iRespawnBatchWindow; }
	int GetMatchSequence() { return m_iSequence; }
	int GetMatchPhase() { return m_iPhase; }
	float GetPhaseEndsAtSeconds() { return m_fEndsAt; }
	string GetMatchArenaId() { return m_sArena; }
	string GetMatchOverrideKey() { return m_sOverride; }
	bool IsWarmupRetiring() { return m_bRetiring; }
	bool ShouldUseWarmupDeployment() { return m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_PREPARING && !m_bRetiring; }
	bool ShouldUseRoundStartDeployment() { return m_iPhase == MS_EMatchPhase.MS_MATCH_PHASE_STARTING; }

	static float GetSynchronizedTimeSeconds()
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
		if (!world) return -1;
		WorldTimestamp now = world.GetServerTimestamp();
		WorldTimestamp zero;
		return now.DiffSeconds(zero);
	}

	override void OnControllableSpawned(IEntity entity)
	{
		if (!Replication.IsServer()) return;
		ConfigurePlayerForCurrentPhase(0, entity, "controllable_spawned");
	}

	void ConfigurePlayerForCurrentPhase(int playerId, IEntity entity, string reason)
	{
		if (!entity) return;
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(entity);
		if (!damage) return;
		bool enable = !ShouldUseWarmupDeployment();
		if (!enable && damage.IsDamageHandlingEnabled()) damage.FullHeal(true);
		damage.EnableDamageHandling(enable);
	}
}
