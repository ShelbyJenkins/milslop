[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Server-only SaltLine-to-OPZO identity and bot lifecycle adapter.")]
class MS_OPZOIdentityAdapterComponentClass : MS_BotIdentityConsumerComponentClass
{
}

// SaltLine owns player identity resolution. OPZO remains mechanically
// independent and receives only opaque IDs plus connection ordering metadata.
class MS_OPZOIdentityAdapterComponent : MS_BotIdentityConsumerComponent
{
	protected static const int BOT_IDENTITY_APPLY_ATTEMPTS = 3;
	protected static const int BOT_IDENTITY_RETRY_DELAY_MS = 500;

	// Server-process lifetime, deliberately static so it outlives this
	// component exactly like OPZO's retained identity registry does. A round
	// restart or a recreated game-mode component must not rebuild the candidate
	// space: every player color already handed out has to stay burned, and
	// rebuilding would reissue colors that living identities are still using.
	protected static ref TW_IdentityColorGenerator s_ColorGenerator;

	// Round-scoped bot colors keyed by SaltLine bot key. The host's match
	// lifecycle takes one for every bot slot at round start and returns them
	// all once the match is disposed, whatever the mode.
	protected ref map<string, int> m_mBotColors = new map<string, int>();
	// The round's shuffled bot keys while their colors are still being issued;
	// the first m_iRoundBotColorsIssued already have one.
	protected ref array<string> m_aRoundBotKeys = {};
	protected int m_iRoundBotColorsIssued;
	protected int m_iRoundBotColorsMs;
	protected int m_iRoundBotColorsFrameMs;

	[Attribute("", UIWidgets.Object, "Identity color generator configuration. Read once when the process-lifetime generator is first constructed; later edits do not affect a running generator.", category: "Mil Slop/Identity Colors")]
	protected ref TW_IdentityColorSettings m_ColorSettings;

	[Attribute("", UIWidgets.ResourceNamePicker, "Warm-up character selected for OPZO MEN profiles.", "et", category: "Mil Slop/Warm-up Identity")]
	protected ResourceName m_rMenWarmupCharacterPrefab;

	[Attribute("", UIWidgets.ResourceNamePicker, "Warm-up character selected for OPZO WOMEN profiles.", "et", category: "Mil Slop/Warm-up Identity")]
	protected ResourceName m_rWomenWarmupCharacterPrefab;

	// The active matchup's teams that author a loadout, and their characters
	// held loaded for the match.
	protected ref array<ref MS_CompiledMatchupTeamAuthoring> m_aLoadoutTeams = {};
	protected ref array<ref Resource> m_aLoadoutResources = {};

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected bool m_bInitialized;
	protected bool m_bInitializationScheduled;
	protected bool m_bHostConfigurationApplied;
	protected bool m_bHostConfigurationErrorLogged;
	protected string m_sHostConfigurationFailure;
	protected SL_TeamSelectionComponent m_SaltLine;
	protected OPZO_BodyIdentityComponent m_OPZO;
	protected MS_BotSpawnProviderComponent m_BotPopulation;
	protected MS_WarmupLoadoutComponent m_WarmupLoadout;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		m_WarmupLoadout = MS_WarmupLoadoutComponent.Cast(
			owner.FindComponent(MS_WarmupLoadoutComponent)
		);
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
		if (!m_bIsProxy)
			ScheduleInitialization();
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!m_bIsProxy)
			ScheduleInitialization();
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		Cleanup();
		super.OnGameModeEnd(data);
	}

	override void OnDelete(IEntity owner)
	{
		Cleanup();
		super.OnDelete(owner);
	}

	protected void ScheduleInitialization()
	{
		if (m_bInitialized || m_bInitializationScheduled || !GetGame())
			return;

		m_bInitializationScheduled = true;
		GetGame().GetCallqueue().CallLater(TryInitialize, 0, false);
	}

	protected void TryInitialize()
	{
		m_bInitializationScheduled = false;
		if (m_bInitialized || m_bIsProxy || !m_Owner)
			return;

		m_SaltLine = SL_TeamSelectionComponent.GetInstance();
		m_OPZO = OPZO_BodyIdentityComponent.GetInstance();
		if (!m_WarmupLoadout)
		{
			m_WarmupLoadout = MS_WarmupLoadoutComponent.Cast(
				m_Owner.FindComponent(MS_WarmupLoadoutComponent)
			);
		}
		if (!m_SaltLine
			|| !m_SaltLine.IsServerAuthoritative()
			|| !m_OPZO
			|| !m_OPZO.IsReady())
		{
			m_bInitializationScheduled = true;
			GetGame().GetCallqueue().CallLater(TryInitialize, 100, false);
			return;
		}

		string configurationReason;
		if (!m_bHostConfigurationApplied
			&& !ApplyHostIdentityConfiguration(configurationReason))
		{
			m_sHostConfigurationFailure = configurationReason;
			if (!m_bHostConfigurationErrorLogged)
			{
				PrintFormat(
					"Mil Slop Identity Adapter: host configuration unavailable reason='%1'",
					configurationReason,
					level: LogLevel.ERROR
				);
				m_bHostConfigurationErrorLogged = true;
			}
			m_bInitializationScheduled = true;
			GetGame().GetCallqueue().CallLater(TryInitialize, 100, false);
			return;
		}

		EnsureColorGenerator();
		// A reset replaces the profile and clears its color, so the new color
		// is issued when OPZO reselects rather than waiting for a rebind that
		// a still-connected player would never produce.
		m_OPZO.GetOnIdentityProfileSelected().Insert(OnIdentityProfileSelected);
		m_OPZO.GetOnGarmentReplaced().Insert(OnGarmentReplaced);

		m_SaltLine.GetOnConnectorRegistered().Insert(OnConnectorRegistered);
		m_SaltLine.GetOnConnectorIdentityChanged().Insert(
			OnConnectorIdentityChanged
		);
		m_SaltLine.GetOnConnectorUnregistered().Insert(OnConnectorUnregistered);
		if (m_BotPopulation)
		{
			m_BotPopulation.GetOnBotActorReady().Insert(OnBotActorReady);
			m_BotPopulation.GetOnBotActorReleased().Insert(OnBotActorReleased);
			m_BotPopulation.GetOnBotSlotRetired().Insert(OnBotSlotRetired);
		}
		if (m_WarmupLoadout)
		{
			m_WarmupLoadout.GetOnWarmupLoadoutApplied().Insert(
				OnWarmupLoadoutApplied
			);
		}
		m_bInitialized = true;

		ReconcileExistingPlayers();
		if (m_BotPopulation)
			ReconcileExistingBots();
		PrintFormat(
			"Mil Slop Identity Adapter: READY boundConnections=%1 retainedProfiles=%2 retainedBotProfiles=%3",
			m_OPZO.GetBoundPlayerConnectionCount(),
			m_OPZO.GetRetainedIdentityCount(),
			m_OPZO.GetRetainedBotIdentityCount(),
			level: LogLevel.DEBUG
		);
	}

	// Mil Slop owns the server-lifetime default selection policy. Apply it
	// before subscribing to SaltLine or reconciling existing connectors so no
	// first-time mapping can race the host-level override.
	protected bool ApplyHostIdentityConfiguration(out string rejectionReason)
	{
		rejectionReason = "";
		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();
		if (!world)
		{
			rejectionReason = "loaded world is unavailable";
			return false;
		}

		array<MS_WorldRootEntity> roots = {};
		MS_WorldRootEntity.CollectRegisteredRoots(
			world,
			roots
		);
		if (roots.Count() != 1)
		{
			rejectionReason = string.Format(
				"expected one Mil Slop world root; found %1",
				roots.Count()
			);
			return false;
		}
		MS_ScenarioWorldRootEntity scenarioRoot =
			MS_ScenarioWorldRootEntity.Cast(roots[0]);
		if (!scenarioRoot)
		{
			rejectionReason = "Mil Slop world root is not an scenario root";
			return false;
		}

		int womenPercentage =
			scenarioRoot.GetOPZOWomenPercentage();
		if (!m_OPZO.SetDefaultWomenPercentageForNewIdentities(
			womenPercentage,
			rejectionReason
		))
		{
			return false;
		}

		m_bHostConfigurationApplied = true;
		return true;
	}

	protected void ReconcileExistingPlayers()
	{
		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (!playerManager)
			return;

		array<int> playerIds = {};
		playerManager.GetPlayers(playerIds);
		SL_TeamMath.SortPlayerIds(playerIds);
		foreach (int playerId : playerIds)
		{
			if (playerId <= 0)
				continue;

			m_SaltLine.RegisterConnector(playerId);
			ReconcilePlayer(playerId);
		}
	}

	protected bool ReconcilePlayer(int playerId)
	{
		int connectionGeneration =
			m_SaltLine.GetConnectorConnectionGeneration(playerId);
		if (connectionGeneration <= 0
			|| !m_OPZO.BeginPlayerConnection(playerId, connectionGeneration))
		{
			return false;
		}

		int resolvedGeneration;
		int identityRevision;
		string playerIdentityId;
		SL_ConnectorIdentityScope identityScope;
		if (!m_SaltLine.TryGetConnectorIdentity(
			playerId,
			resolvedGeneration,
			identityRevision,
			playerIdentityId,
			identityScope
		))
		{
			return true;
		}
		if (resolvedGeneration != connectionGeneration)
			return false;

		OPZO_PlayerConnectionState connection =
			m_OPZO.GetPlayerConnectionState(playerId);
		if (!connection || connection.m_sPlayerIdentityId.IsEmpty())
		{
			return BindAndEnsureColor(
				playerId,
				connectionGeneration,
				identityRevision,
				playerIdentityId
			);
		}

		if (connection.m_sPlayerIdentityId == playerIdentityId)
		{
			return BindAndEnsureColor(
				playerId,
				connectionGeneration,
				identityRevision,
				playerIdentityId
			);
		}

		// SaltLine's current connector snapshot is authoritative. This path
		// repairs an event missed during adapter startup without re-resolving or
		// classifying either identity in OPZO.
		return RebindAndEnsureColor(
			playerId,
			connectionGeneration,
			identityRevision,
			connection.m_sPlayerIdentityId,
			playerIdentityId
		);
	}

	//------------------------------------------------------------------------
	// Identity colors
	//
	// TastyWax owns generation and OPZO owns retention; neither addon knows
	// about the other, and this adapter is the only place they meet.
	//------------------------------------------------------------------------

	protected void EnsureColorGenerator()
	{
		// Built once per server process. A later game-mode teardown leaves it
		// standing so that already-issued colors stay burned.
		if (s_ColorGenerator && s_ColorGenerator.IsInitialized())
			return;

		TW_IdentityColorSettings settings = m_ColorSettings;
		if (!settings)
			settings = TW_IdentityColorSettings.CreateDefaults();

		s_ColorGenerator = new TW_IdentityColorGenerator();
		if (!s_ColorGenerator.Initialize(settings))
		{
			PrintFormat(
				"Mil Slop Identity Adapter: color generator unavailable reason=%1",
				s_ColorGenerator.GetInitializationError(),
				level: LogLevel.ERROR
			);
			return;
		}
	}

	protected bool BindAndEnsureColor(
		int playerId,
		int connectionGeneration,
		int identityRevision,
		string playerIdentityId)
	{
		if (!m_OPZO.BindPlayerIdentity(
			playerId,
			connectionGeneration,
			identityRevision,
			playerIdentityId
		))
		{
			return false;
		}

		if (!UpdateWarmupCharacterPrefab(playerId, playerIdentityId))
			return false;

		EnsureProfileColor(playerIdentityId);
		ApplyWarmupGarmentColorForPlayer(playerId);
		return true;
	}

	protected bool RebindAndEnsureColor(
		int playerId,
		int connectionGeneration,
		int identityRevision,
		string previousIdentityId,
		string currentIdentityId)
	{
		if (!m_OPZO.RebindPlayerIdentity(
			playerId,
			connectionGeneration,
			identityRevision,
			previousIdentityId,
			currentIdentityId
		))
		{
			return false;
		}

		if (!UpdateWarmupCharacterPrefab(playerId, currentIdentityId))
			return false;

		EnsureProfileColor(currentIdentityId);
		ApplyWarmupGarmentColorForPlayer(playerId);
		return true;
	}

	// Idempotent by design, and keyed only by the opaque identity. A reconnect
	// under a different numeric playerId finds the stored color and consumes
	// nothing; a profile that OPZO has just selected or reselected has no color
	// and receives a freshly generated one. The replaced color is never handed
	// back to the generator.
	protected void OnIdentityProfileSelected(string playerIdentityId)
	{
		UpdateWarmupCharacterPrefabsForIdentity(playerIdentityId);
		EnsureProfileColor(playerIdentityId);
		ApplyWarmupGarmentColorForIdentity(playerIdentityId);
	}

	protected void EnsureProfileColor(string playerIdentityId)
	{
		if (!m_OPZO || playerIdentityId.IsEmpty())
			return;

		if (m_OPZO.HasProfileColor(playerIdentityId))
			return;

		if (!s_ColorGenerator || !s_ColorGenerator.IsInitialized())
		{
			PrintFormat(
				"Mil Slop Identity Adapter: color not assigned identityHash=%1 reason=generator_unavailable",
				playerIdentityId.Hash(),
				level: LogLevel.ERROR
			);
			return;
		}

		FinishRoundBotColors();
		Color color = s_ColorGenerator.RequestColor();
		if (!color)
		{
			PrintFormat(
				"Mil Slop Identity Adapter: color not assigned identityHash=%1 reason=request_returned_no_color",
				playerIdentityId.Hash(),
				level: LogLevel.ERROR
			);
			return;
		}

		int packedColor = color.PackToInt();
		if (!m_OPZO.SetProfileColor(playerIdentityId, packedColor))
		{
			// The color stays burned. Returning it to circulation would break
			// the never-reuse rule for the sake of an identity that OPZO no
			// longer retains.
			PrintFormat(
				"Mil Slop Identity Adapter: color issued but not stored identityHash=%1 packedColor=%2",
				playerIdentityId.Hash(),
				packedColor,
				level: LogLevel.ERROR
			);
			return;
		}
	}

	//------------------------------------------------------------------------
	// Warm-up identity presentation
	//
	// AL owns when a staging body is needed. This assembly adapter translates
	// OPZO's retained gender into an opaque per-player prefab choice and applies
	// the retained color to that prefab's presentation garment. OPZO gives the
	// body its profile's face and skin once the player has it.
	//------------------------------------------------------------------------

	// Resolution shared with the presentation fixture.
	ResourceName GetWarmupCharacterPrefabForIdentity(OPZO_PlayerIdentityState identity)
	{
		if (!identity)
			return ResourceName.Empty;

		switch (identity.m_eGender)
		{
			case OPZO_BodyIdentityGender.MEN:
				return m_rMenWarmupCharacterPrefab;

			case OPZO_BodyIdentityGender.WOMEN:
				return m_rWomenWarmupCharacterPrefab;
		}

		return ResourceName.Empty;
	}

	bool IsInitialized()
	{
		return m_bInitialized;
	}

	// Startup check of the characters this adapter can hand to spawning. A
	// warm-up that requires a per-player prefab waits forever without one.
	void ValidateCharacters(MS_StartupContext context, bool requirePlayerPrefab)
	{
		if (requirePlayerPrefab)
		{
			context.RequireResource(m_rMenWarmupCharacterPrefab, SCR_ChimeraCharacter, "identity: MEN warm-up character");
			context.RequireResource(m_rWomenWarmupCharacterPrefab, SCR_ChimeraCharacter, "identity: WOMEN warm-up character");
		}
	}

	// The host identity configuration's last rejection, while it keeps failing.
	string GetHostConfigurationFailure()
	{
		return m_sHostConfigurationFailure;
	}

	// The scenario hands over the teams of the matchup it activates, and null
	// when the match ends. A team's authored loadout replaces its faction kit.
	void SetMatchupTeams(array<ref MS_CompiledMatchupTeamAuthoring> teams)
	{
		m_aLoadoutTeams.Clear();
		m_aLoadoutResources.Clear();
		if (!teams)
			return;
		foreach (MS_CompiledMatchupTeamAuthoring team : teams)
		{
			if (team.m_rMenCharacterPrefab.IsEmpty())
				continue;
			m_aLoadoutTeams.Insert(team);
			m_aLoadoutResources.Insert(Resource.Load(team.m_rMenCharacterPrefab));
			m_aLoadoutResources.Insert(Resource.Load(team.m_rWomenCharacterPrefab));
		}
	}

	// The character a player, or with no player a bot, spawns as: its team's
	// authored loadout for its profile's gender. An empty prefab leaves the
	// mode's own. False while the team authors one and OPZO has given no
	// profile to choose by.
	bool ResolveCharacter(int playerId, string botKey, string teamKey, out ResourceName prefab, bool reserve = true)
	{
		prefab = ResourceName.Empty;
		MS_CompiledMatchupTeamAuthoring loadout;
		foreach (MS_CompiledMatchupTeamAuthoring team : m_aLoadoutTeams)
		{
			if (team.m_sTeamKey == teamKey)
				loadout = team;
		}
		if (!loadout)
			return true;
		if (!m_OPZO)
			return false;

		OPZO_BodyIdentityGender gender;
		if (playerId > 0)
		{
			OPZO_PlayerIdentityState player = m_OPZO.GetPlayerSpawnIdentity(playerId, reserve);
			if (player)
				gender = player.m_eGender;
		}
		else if (m_OPZO.EnsureBotIdentity(botKey))
		{
			OPZO_BotIdentityState bot = m_OPZO.GetBotIdentity(botKey);
			if (bot)
				gender = bot.m_eGender;
		}
		if (gender == OPZO_BodyIdentityGender.MEN)
			prefab = loadout.m_rMenCharacterPrefab;
		else if (gender == OPZO_BodyIdentityGender.WOMEN)
			prefab = loadout.m_rWomenCharacterPrefab;
		return !prefab.IsEmpty();
	}

	// The character a mode spawns for a bot: its team's authored loadout, or
	// else the mode's own. Null when the loadout cannot be chosen.
	static Resource ResolveBotCharacter(string botKey, string teamKey, Resource modeCharacter)
	{
		MS_OPZOIdentityAdapterComponent adapter = MS_OPZOIdentityAdapterComponent.Cast(
			GetGame().GetGameMode().FindComponent(MS_OPZOIdentityAdapterComponent));
		ResourceName prefab;
		if (adapter && !adapter.ResolveCharacter(0, botKey, teamKey, prefab))
		{
			PrintFormat(
				"Mil Slop Identity Adapter: team loadout unavailable team=%1 botKeyHash=%2 reason=bot_profile_missing",
				teamKey,
				botKey.Hash(),
				level: LogLevel.ERROR
			);
			return null;
		}
		if (!prefab.IsEmpty())
			return Resource.Load(prefab);
		if (teamKey == "FFA" && modeCharacter && modeCharacter.IsValid()
			&& modeCharacter.GetResource().GetResourceName() == MS_FFARiflemanKits.PREFAB)
			return Resource.Load(MS_DeploymentStateComponent.GetInstance().m_RiflemanKits.Resolve("bot:" + botKey));
		return modeCharacter;
	}

	// A body spawned from a team's authored loadout, whose garment shows its
	// identity color.
	protected bool IsLoadoutCharacter(IEntity actor)
	{
		if (!actor || actor.IsDeleted() || !actor.GetPrefabData())
			return false;
		ResourceName prefab = actor.GetPrefabData().GetPrefabName();
		foreach (MS_CompiledMatchupTeamAuthoring team : m_aLoadoutTeams)
		{
			if (prefab == team.m_rMenCharacterPrefab || prefab == team.m_rWomenCharacterPrefab)
				return true;
		}
		return false;
	}

	// A loadout body takes the face and skin of the player it is for, or else
	// of its bot.
	void ApplyLoadoutCharacterIdentity(IEntity actor, string playerIdentityId, string botKey, int spawningPlayerId = 0)
	{
		if (!m_OPZO || !IsLoadoutCharacter(actor))
			return;
		bool applied;
		if (spawningPlayerId > 0)
			applied = m_OPZO.ApplySpawnOutfit(spawningPlayerId, actor);
		else if (playerIdentityId.IsEmpty())
			applied = m_OPZO.ApplyBotIdentity(botKey, actor);
		else
			applied = m_OPZO.ApplyIdentity(playerIdentityId, actor);
		if (!applied)
		{
			PrintFormat(
				"Mil Slop Identity Adapter: loadout character appearance application failed identityHash=%1 botKeyHash=%2",
				playerIdentityId.Hash(),
				botKey.Hash(),
				level: LogLevel.ERROR
			);
		}
	}

	// For a mode that attaches no bot provider here: a team loadout's bot
	// still takes its own face and identity color.
	void DressLoadoutBot(string botKey, IEntity actor)
	{
		ApplyLoadoutCharacterIdentity(actor, "", botKey);
		int packedColor;
		if (TryGetBotColor(botKey, packedColor))
			ApplyLoadoutCharacterColor(actor, packedColor);
	}

	void ApplyLoadoutCharacterColor(IEntity actor, int packedColor)
	{
		if (!IsLoadoutCharacter(actor))
			return;
		SCR_CharacterInventoryStorageComponent storage = SCR_CharacterInventoryStorageComponent.Cast(
			actor.FindComponent(SCR_CharacterInventoryStorageComponent));
		if (!storage)
			return;
		IEntity garment = storage.GetClothFromArea(LoadoutJacketArea);
		if (!garment)
			return;
		TW_WarmupGarmentColorComponent color = TW_WarmupGarmentColorComponent.Cast(
			garment.FindComponent(TW_WarmupGarmentColorComponent));
		if (color)
			color.SetPackedColor(packedColor);
	}

	// OPZO dresses each identity in garments fitted to her body; her own keeps
	// the identity color the garment it replaced showed.
	protected void OnGarmentReplaced(IEntity replaced, IEntity garment)
	{
		TW_WarmupGarmentColorComponent from = TW_WarmupGarmentColorComponent.Cast(
			replaced.FindComponent(TW_WarmupGarmentColorComponent));
		TW_WarmupGarmentColorComponent to = TW_WarmupGarmentColorComponent.Cast(
			garment.FindComponent(TW_WarmupGarmentColorComponent));
		int packedColor;
		if (from && to && from.TryGetPackedColor(packedColor))
			to.SetPackedColor(packedColor);
	}

	override void OnPlayerSpawnFinalize_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnHandlerComponent handlerComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		super.OnPlayerSpawnFinalize_S(requestComponent, handlerComponent, data, entity);
		if (m_bIsProxy || !m_bInitialized || !requestComponent || !IsLoadoutCharacter(entity))
			return;
		OPZO_PlayerConnectionState connection = m_OPZO.GetPlayerConnectionState(requestComponent.GetPlayerId());
		int packedColor;
		if (connection && m_OPZO.TryGetProfileColor(connection.m_sPlayerIdentityId, packedColor))
			ApplyLoadoutCharacterColor(entity, packedColor);
	}

	protected bool UpdateWarmupCharacterPrefab(
		int playerId,
		string playerIdentityId)
	{
		if (!m_WarmupLoadout || !m_WarmupLoadout.IsEnabled())
			return true;

		if (!m_OPZO || playerId <= 0 || playerIdentityId.IsEmpty())
			return false;

		OPZO_PlayerIdentityState identity = m_OPZO.GetIdentity(playerIdentityId);
		if (!identity)
			return false;

		ResourceName characterPrefab = GetWarmupCharacterPrefabForIdentity(identity);

		if (characterPrefab.IsEmpty())
		{
			PrintFormat(
				"Mil Slop Identity Adapter: warmup character unavailable playerId=%1 identityHash=%2 gender=%3",
				playerId,
				playerIdentityId.Hash(),
				typename.EnumToString(
					OPZO_BodyIdentityGender,
					identity.m_eGender
				),
				level: LogLevel.ERROR
			);
			return false;
		}

		if (!m_WarmupLoadout.SetWarmupCharacterPrefabForPlayer(
				playerId,
				characterPrefab
			))
		{
			PrintFormat(
				"Mil Slop Identity Adapter: warmup character unavailable playerId=%1 identityHash=%2 gender=%3",
				playerId,
				playerIdentityId.Hash(),
				typename.EnumToString(
					OPZO_BodyIdentityGender,
					identity.m_eGender
				),
				level: LogLevel.ERROR
			);
			return false;
		}

		return true;
	}

	bool PrepareWarmupCharacterForSpawn(int playerId)
	{
		if (!m_WarmupLoadout)
			return false;
		if (!m_OPZO || (m_rMenWarmupCharacterPrefab.IsEmpty() && m_rWomenWarmupCharacterPrefab.IsEmpty()))
			return !m_WarmupLoadout.RequiresPlayerCharacterPrefab();
		ResourceName prefab = GetWarmupCharacterPrefabForIdentity(m_OPZO.GetPlayerSpawnIdentity(playerId));
		if (prefab.IsEmpty())
			return !m_WarmupLoadout.RequiresPlayerCharacterPrefab();
		return m_WarmupLoadout.SetWarmupCharacterPrefabForPlayer(playerId, prefab);
	}

	protected void UpdateWarmupCharacterPrefabsForIdentity(
		string playerIdentityId)
	{
		if (!m_WarmupLoadout || playerIdentityId.IsEmpty() || !GetGame()
			|| !GetGame().GetPlayerManager())
		{
			return;
		}

		array<int> playerIds = {};
		GetGame().GetPlayerManager().GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			OPZO_PlayerConnectionState connection =
				m_OPZO.GetPlayerConnectionState(playerId);
			if (connection
				&& connection.m_sPlayerIdentityId == playerIdentityId)
			{
				UpdateWarmupCharacterPrefab(playerId, playerIdentityId);
			}
		}
	}

	protected void OnWarmupLoadoutApplied(
		int playerId,
		IEntity playerEntity)
	{
		ApplyWarmupGarmentColor(
			playerId,
			playerEntity,
			GetWarmupGarmentEntity(playerId, playerEntity)
		);
	}

	protected void ApplyWarmupGarmentColorForPlayer(int playerId)
	{
		if (!m_WarmupLoadout || !GetGame() || !GetGame().GetPlayerManager())
			return;

		IEntity playerEntity =
			GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		IEntity garmentEntity = GetWarmupGarmentEntity(playerId, playerEntity);
		if (garmentEntity)
			ApplyWarmupGarmentColor(playerId, playerEntity, garmentEntity);
	}

	protected void ApplyWarmupGarmentColorForIdentity(string playerIdentityId)
	{
		if (playerIdentityId.IsEmpty() || !GetGame()
			|| !GetGame().GetPlayerManager())
		{
			return;
		}

		array<int> playerIds = {};
		GetGame().GetPlayerManager().GetPlayers(playerIds);
		foreach (int playerId : playerIds)
		{
			OPZO_PlayerConnectionState connection =
				m_OPZO.GetPlayerConnectionState(playerId);
			if (connection
				&& connection.m_sPlayerIdentityId == playerIdentityId)
			{
				ApplyWarmupGarmentColorForPlayer(playerId);
			}
		}
	}

	protected IEntity GetWarmupGarmentEntity(
		int playerId,
		IEntity playerEntity)
	{
		if (!m_WarmupLoadout
			|| !m_WarmupLoadout.IsWarmupCharacterForPlayer(
				playerId,
				playerEntity
			))
		{
			return null;
		}

		OPZO_PlayerConnectionState connection =
			m_OPZO.GetPlayerConnectionState(playerId);
		if (!connection || connection.m_sPlayerIdentityId.IsEmpty())
			return null;

		OPZO_PlayerIdentityState identity =
			m_OPZO.GetIdentity(connection.m_sPlayerIdentityId);
		if (!identity || identity.m_eGender == OPZO_BodyIdentityGender.UNASSIGNED)
			return null;

		SCR_InventoryStorageManagerComponent inventory =
			SCR_InventoryStorageManagerComponent.Cast(
				playerEntity.FindComponent(SCR_InventoryStorageManagerComponent)
			);
		if (!inventory)
			return null;

		SCR_CharacterInventoryStorageComponent characterStorage =
			inventory.GetCharacterStorage();
		if (!characterStorage)
			return null;

		return characterStorage.GetClothFromArea(LoadoutJacketArea);
	}

	protected bool ApplyWarmupGarmentColor(
		int playerId,
		IEntity playerEntity,
		IEntity garmentEntity)
	{
		if (!m_OPZO || playerId <= 0 || !playerEntity
			|| playerEntity.IsDeleted() || !garmentEntity
			|| garmentEntity.IsDeleted())
		{
			return false;
		}

		OPZO_PlayerConnectionState connection =
			m_OPZO.GetPlayerConnectionState(playerId);
		if (!connection || connection.m_sPlayerIdentityId.IsEmpty())
			return false;

		int packedColor;
		if (!m_OPZO.TryGetProfileColor(
			connection.m_sPlayerIdentityId,
			packedColor
		))
		{
			return false;
		}

		TW_WarmupGarmentColorComponent colorComponent =
			TW_WarmupGarmentColorComponent.Cast(
				garmentEntity.FindComponent(TW_WarmupGarmentColorComponent)
			);
		if (!colorComponent)
		{
			PrintFormat(
				"Mil Slop Identity Adapter: warmup garment color failed playerId=%1 identityHash=%2 reason=missing_color_component",
				playerId,
				connection.m_sPlayerIdentityId.Hash(),
				level: LogLevel.ERROR
			);
			return false;
		}

		if (!colorComponent.SetPackedColor(packedColor))
		{
			PrintFormat(
				"Mil Slop Identity Adapter: warmup garment color failed playerId=%1 identityHash=%2 reason=material_application_failed",
				playerId,
				connection.m_sPlayerIdentityId.Hash(),
				level: LogLevel.ERROR
			);
			return false;
		}

		PrintFormat(
			"Mil Slop Identity Adapter: warmup garment color applied playerId=%1 identityHash=%2 packedColor=%3",
			playerId,
			connection.m_sPlayerIdentityId.Hash(),
			packedColor,
			level: LogLevel.DEBUG
		);
		return true;
	}

	protected void OnConnectorRegistered(
		int playerId,
		int connectionGeneration)
	{
		if (m_WarmupLoadout)
			m_WarmupLoadout.ClearWarmupCharacterPrefabForPlayer(playerId);

		if (!m_OPZO.BeginPlayerConnection(playerId, connectionGeneration))
		{
			PrintFormat(
				"Mil Slop Identity Adapter: connection begin rejected playerId=%1 generation=%2",
				playerId,
				connectionGeneration,
				level: LogLevel.ERROR
			);
		}
	}

	protected void OnConnectorIdentityChanged(
		int playerId,
		int connectionGeneration,
		int identityRevision,
		string previousIdentityId,
		string currentIdentityId,
		SL_ConnectorIdentityScope previousScope,
		SL_ConnectorIdentityScope currentScope)
	{
		if (!m_OPZO.BeginPlayerConnection(playerId, connectionGeneration))
			return;

		bool applied;
		if (previousIdentityId.IsEmpty())
		{
			applied = BindAndEnsureColor(
				playerId,
				connectionGeneration,
				identityRevision,
				currentIdentityId
			);
		}
		else
		{
			applied = RebindAndEnsureColor(
				playerId,
				connectionGeneration,
				identityRevision,
				previousIdentityId,
				currentIdentityId
			);
		}

		if (!applied)
		{
			PrintFormat(
				"Mil Slop Identity Adapter: identity event not reconciled playerId=%1 generation=%2 revision=%3 previousScope=%4 currentScope=%5",
				playerId,
				connectionGeneration,
				identityRevision,
				typename.EnumToString(SL_ConnectorIdentityScope, previousScope),
				typename.EnumToString(SL_ConnectorIdentityScope, currentScope),
				level: LogLevel.ERROR
			);
		}
	}

	protected void OnConnectorUnregistered(
		int playerId,
		int connectionGeneration)
	{
		if (m_WarmupLoadout)
			m_WarmupLoadout.ClearWarmupCharacterPrefabForPlayer(playerId);

		m_OPZO.UnbindPlayerConnection(playerId, connectionGeneration);
	}

	override void SetBotProvider(MS_BotSpawnProviderComponent provider)
	{
		if (m_BotPopulation == provider) return;
		if (m_bInitialized && m_BotPopulation)
		{
			m_BotPopulation.GetOnBotActorReady().Remove(OnBotActorReady);
			m_BotPopulation.GetOnBotActorReleased().Remove(OnBotActorReleased);
			m_BotPopulation.GetOnBotSlotRetired().Remove(OnBotSlotRetired);
		}
		m_BotPopulation = provider;
		if (m_bInitialized && provider)
		{
			provider.GetOnBotActorReady().Insert(OnBotActorReady);
			provider.GetOnBotActorReleased().Insert(OnBotActorReleased);
			provider.GetOnBotSlotRetired().Insert(OnBotSlotRetired);
			ReconcileExistingBots();
		}
	}

	protected void ReconcileExistingBots()
	{
		foreach (MS_BotActorBinding binding :
			m_BotPopulation.GetManagedBotActorBindings())
		{
			if (binding)
				OnBotActorReady(binding.m_sBotKey, binding.m_Actor);
		}
	}

	protected void OnBotActorReady(string botKey, IEntity actor)
	{
		ApplyBotActorIdentity(botKey, actor, 1);
		int packedColor;
		if (TryGetBotColor(botKey, packedColor))
			ApplyLoadoutCharacterColor(actor, packedColor);
	}

	override bool TryGetBotColor(string botKey, out int packedColor)
	{
		FinishRoundBotColors();
		return m_mBotColors.Find(botKey, packedColor);
	}

	// One batch covers every bot slot SaltLine configured for the round, so a
	// bot that first spawns mid-round already has its color.
	override void AcquireRoundBotColors()
	{
		SL_TeamSelectionComponent saltLine = SL_TeamSelectionComponent.GetInstance();
		if (!saltLine || !s_ColorGenerator || !s_ColorGenerator.IsInitialized())
		{
			PrintFormat(
				"Mil Slop Identity Adapter: round bot colors not assigned reason=saltline_or_generator_unavailable",
				level: LogLevel.ERROR
			);
			return;
		}

		FinishRoundBotColors();
		array<string> botKeys = {};
		foreach (SL_BotSlot slot : saltLine.GetBotSlots())
		{
			if (slot && !slot.botKey.IsEmpty() && !m_mBotColors.Contains(slot.botKey))
				botKeys.Insert(slot.botKey);
		}
		if (botKeys.IsEmpty())
			return;

		// Selection is deterministic for a given held set, so the same humans
		// would hand slot N the same color every round. Shuffling the slots
		// keeps each round's pairing random.
		for (int last = botKeys.Count() - 1; last > 0; last--)
			botKeys.SwapItems(last, Math.RandomInt(0, last + 1));

		m_aRoundBotKeys = botKeys;
		m_iRoundBotColorsIssued = 0;
		m_iRoundBotColorsMs = 0;
		m_iRoundBotColorsFrameMs = 0;
		// One color a frame keeps the batch off a single long server frame.
		// Every other use of the generator finishes the batch first, so requests
		// keep their order and the colors match one synchronous batch.
		GetGame().GetCallqueue().CallLater(IssueRoundBotColors, 0, true, 1);
	}

	protected void FinishRoundBotColors()
	{
		IssueRoundBotColors(m_aRoundBotKeys.Count() - m_iRoundBotColorsIssued);
	}

	protected void IssueRoundBotColors(int count)
	{
		if (m_aRoundBotKeys.IsEmpty())
			return;

		array<int> packedColors = {};
		int startMs = System.GetTickCount();
		int issuedCount = s_ColorGenerator.RequestColors(count, packedColors);
		int durationMs = System.GetTickCount() - startMs;
		m_iRoundBotColorsMs += durationMs;
		m_iRoundBotColorsFrameMs = Math.Max(m_iRoundBotColorsFrameMs, durationMs);
		foreach (int packedColor : packedColors)
		{
			m_mBotColors.Set(m_aRoundBotKeys[m_iRoundBotColorsIssued], packedColor);
			m_iRoundBotColorsIssued++;
		}
		bool exhausted = issuedCount < count;
		if (!exhausted && m_iRoundBotColorsIssued < m_aRoundBotKeys.Count())
			return;

		if (GetGame())
			GetGame().GetCallqueue().Remove(IssueRoundBotColors);
		LogLevel logLevel = LogLevel.DEBUG;
		if (exhausted)
			logLevel = LogLevel.ERROR;
		PrintFormat(
			"Mil Slop Identity Adapter: round bot colors assigned count=%1 requested=%2 durationMs=%3 frameMs=%4 issued=%5 remaining=%6",
			m_iRoundBotColorsIssued,
			m_aRoundBotKeys.Count(),
			m_iRoundBotColorsMs,
			m_iRoundBotColorsFrameMs,
			s_ColorGenerator.GetIssuedColorCount(),
			s_ColorGenerator.GetRemainingCandidateCount(),
			level: logLevel
		);
		m_aRoundBotKeys.Clear();
	}

	override void ReleaseRoundBotColors()
	{
		FinishRoundBotColors();
		if (m_mBotColors.IsEmpty())
			return;

		array<int> packedColors = {};
		foreach (string botKey, int packedColor : m_mBotColors)
			packedColors.Insert(packedColor);
		m_mBotColors.Clear();

		s_ColorGenerator.ReleaseColors(packedColors);
	}

	// Cosmetics are Mil Slop host presentation: a live managed bot is never
	// deleted or resignalled to the mode over an appearance failure. A bounded
	// retry absorbs transient not-ready windows; a terminal failure leaves the
	// actor in combat with its default appearance.
	protected void ApplyBotActorIdentity(string botKey, IEntity actor, int attempt)
	{
		if (m_BotPopulation && m_BotPopulation.IsPlayerStandIn(botKey)) return;
		if (!m_bInitialized || !m_OPZO || !actor || actor.IsDeleted()
			|| !IsCurrentBotActor(botKey, actor))
		{
			return;
		}

		if (m_OPZO.EnsureBotIdentity(botKey)
			&& m_OPZO.ApplyBotIdentity(botKey, actor))
		{
			return;
		}

		if (attempt < BOT_IDENTITY_APPLY_ATTEMPTS && GetGame())
		{
			GetGame().GetCallqueue().CallLater(
				ApplyBotActorIdentity,
				BOT_IDENTITY_RETRY_DELAY_MS,
				false,
				botKey,
				actor,
				attempt + 1
			);
			return;
		}

		PrintFormat(
			"Mil Slop Identity Adapter: bot appearance application failed botKeyHash=%1 attempts=%2",
			botKey.Hash(),
			attempt,
			level: LogLevel.ERROR
		);
	}

	protected bool IsCurrentBotActor(string botKey, IEntity actor)
	{
		return m_BotPopulation
			&& m_BotPopulation.IsManagedBotActor(botKey, actor);
	}

	protected void OnBotActorReleased(string botKey, IEntity actor)
	{
		// OPZO bot profiles are keyed only by the logical SaltLine bot key, so
		// releasing a physical actor requires no profile mutation.
	}

	protected void OnBotSlotRetired(string botKey)
	{
		m_OPZO.RetireBotIdentity(botKey);
	}

	//------------------------------------------------------------------------
	// Test-only observability. The integration fixture drives OPZO and lets this
	// production component receive the real callbacks; these accessors expose
	// only enough state to verify issuance deltas and burn retention.
	//------------------------------------------------------------------------

	bool TestOnly_IsInitialized()
	{
		return m_bInitialized && m_OPZO && s_ColorGenerator
			&& s_ColorGenerator.IsInitialized();
	}

	int TestOnly_GetIssuedColorCount()
	{
		if (!s_ColorGenerator || !s_ColorGenerator.IsInitialized())
			return -1;

		return s_ColorGenerator.GetIssuedColorCount();
	}

	bool TestOnly_HasIssuedColor(int packedColor)
	{
		return s_ColorGenerator && s_ColorGenerator.IsInitialized()
			&& s_ColorGenerator.TestOnly_HasIssuedColor(packedColor);
	}

	protected void Cleanup()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(TryInitialize);
			GetGame().GetCallqueue().Remove(ApplyBotActorIdentity);
		}
		m_bInitializationScheduled = false;
		m_bHostConfigurationApplied = false;
		m_bHostConfigurationErrorLogged = false;

		if (m_bInitialized && m_SaltLine)
		{
			m_SaltLine.GetOnConnectorRegistered().Remove(OnConnectorRegistered);
			m_SaltLine.GetOnConnectorIdentityChanged().Remove(
				OnConnectorIdentityChanged
			);
			m_SaltLine.GetOnConnectorUnregistered().Remove(
				OnConnectorUnregistered
			);
		}
		if (m_bInitialized && m_BotPopulation)
		{
			m_BotPopulation.GetOnBotActorReady().Remove(OnBotActorReady);
			m_BotPopulation.GetOnBotActorReleased().Remove(OnBotActorReleased);
			m_BotPopulation.GetOnBotSlotRetired().Remove(OnBotSlotRetired);
		}
		if (m_bInitialized && m_WarmupLoadout)
		{
			m_WarmupLoadout.GetOnWarmupLoadoutApplied().Remove(
				OnWarmupLoadoutApplied
			);
			m_WarmupLoadout.ClearWarmupCharacterPrefabSelections();
		}
		if (m_bInitialized && m_OPZO)
		{
			m_OPZO.GetOnIdentityProfileSelected().Remove(
				OnIdentityProfileSelected
			);
			m_OPZO.GetOnGarmentReplaced().Remove(OnGarmentReplaced);
		}

		// s_ColorGenerator is deliberately left standing. It has server-process
		// lifetime, so tearing it down here would reissue colors that retained
		// identities are still using. Bot colors are round-scoped and go back.
		ReleaseRoundBotColors();

		m_bInitialized = false;
		m_SaltLine = null;
		m_OPZO = null;
		m_BotPopulation = null;
		m_WarmupLoadout = null;
		m_Owner = null;
	}
}
