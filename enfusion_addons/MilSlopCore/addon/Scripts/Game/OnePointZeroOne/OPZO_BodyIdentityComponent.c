[ComponentEditorProps(category: "GameScripted/OnePointZeroOne", description: "Runtime-only, server-authoritative body identity service keyed by an opaque host-supplied identity.")]
class OPZO_BodyIdentityComponentClass : SCR_BaseGameModeComponentClass
{
}

class OPZO_BodyIdentityComponent : SCR_BaseGameModeComponent
{
	protected static const int MAX_SETTINGS_BYTES = 16384;
	protected static const int MAX_PROFILE_ID_LENGTH = 64;
	protected static const int MAX_DISPLAY_NAME_LENGTH = 128;
	protected static const int MAX_BOT_KEY_LENGTH = 128;
	protected static const int MAX_PLAYER_IDENTITY_ID_LENGTH = 128;
	protected static const string DEFAULT_SELECTION_POLICY_KEY = "default";
	protected static OPZO_BodyIdentityComponent s_Instance;
	protected static ref map<string, ref OPZO_PlayerIdentityState> s_mRuntimeIdentities =
		new map<string, ref OPZO_PlayerIdentityState>();
	protected static ref map<string, ref OPZO_BotIdentityState> s_mRuntimeBotIdentities =
		new map<string, ref OPZO_BotIdentityState>();

	[Attribute("0", UIWidgets.EditBox, "Optional global MEN relative share. Leave both global shares at zero when every consumer uses a named policy.", "0 1000000 1", category: "OnePointZeroOne/Relative Gender Shares")]
	protected int DefaultMenShare;

	[Attribute("0", UIWidgets.EditBox, "Optional global WOMEN relative share. Leave both global shares at zero when every consumer uses a named policy.", "0 1000000 1", category: "OnePointZeroOne/Relative Gender Shares")]
	protected int DefaultWomenShare;

	[Attribute("1", UIWidgets.CheckBox, "Load a complete startup settings override from the server profile when the file exists.", category: "OnePointZeroOne/Relative Gender Shares")]
	protected bool UseProfileSettingsOverride;

	[Attribute("$profile:OnePointZeroOne/body-identity-settings.json", UIWidgets.EditBox, "Optional schema-version 1 server settings path.", category: "OnePointZeroOne/Relative Gender Shares")]
	protected string ProfileSettingsPath;

	[Attribute("", UIWidgets.Object, "Optional named selection policies used by consumers that need different initial gender shares.", category: "OnePointZeroOne/Selection Policies")]
	protected ref array<ref OPZO_BodyIdentitySelectionPolicy> SelectionPolicies;

	[Attribute("", UIWidgets.Object, "Consumer-provided catalogs merged and sealed during startup.", category: "OnePointZeroOne/Catalogs")]
	protected ref array<ref OPZO_BodyIdentityCatalogRegistration> Catalogs;

	protected bool m_bIsProxy;
	protected bool m_bServiceInitialised;
	protected bool m_bReady;
	protected bool m_bProfileOverrideActive;
	protected bool m_bAbortScheduled;
	protected bool m_bAbortRequested;
	protected int m_iActiveMenShare;
	protected int m_iActiveWomenShare;
	protected string m_sStartupError;
	protected SCR_PossessingManagerComponent m_PossessingManager;

	protected ref array<ref OPZO_BodyIdentityProfile> m_aMenProfiles = {};
	protected ref array<ref OPZO_BodyIdentityProfile> m_aWomenProfiles = {};
	protected ref set<ResourceName> m_aRegisteredGarments = new set<ResourceName>();
	protected ref map<string, ref OPZO_BodyIdentitySelectionPolicy> m_mSelectionPolicies =
		new map<string, ref OPZO_BodyIdentitySelectionPolicy>();
	protected ref map<int, string> m_mConnectionSelectionPolicyKeys =
		new map<int, string>();
	protected ref map<string, ref OPZO_PlayerIdentityState> m_mIdentities;
	protected ref map<string, ref OPZO_BotIdentityState> m_mBotIdentities;
	protected ref map<int, ref OPZO_PlayerConnectionState> m_mPlayerConnections =
		new map<int, ref OPZO_PlayerConnectionState>();
	protected ref map<IEntity, string> m_mEntityIdentityIds = new map<IEntity, string>();

	// Constructed lazily, so a deployment with no subscriber never allocates
	// one. OPZO itself does nothing with the result.
	protected ref OPZO_IdentityProfileSelectedInvoker m_OnIdentityProfileSelected;
	protected ref OPZO_GarmentReplacedInvoker m_OnGarmentReplaced = new OPZO_GarmentReplacedInvoker();

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_bIsProxy = rpl && rpl.IsProxy();
		if (m_bIsProxy)
			return;

		ref array<Managed> components = {};
		int componentCount = owner.FindComponents(OPZO_BodyIdentityComponent, components);
		if (componentCount != 1)
		{
			RejectStartup(string.Format(
				"authoritative game mode must contain exactly one OPZO_BodyIdentityComponent; found %1",
				componentCount
			));
			return;
		}

		s_Instance = this;
		m_mIdentities = s_mRuntimeIdentities;
		m_mBotIdentities = s_mRuntimeBotIdentities;
		InitialiseService(owner);
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (m_bIsProxy)
			return;

		if (!m_bReady)
		{
			AbortStartup();
			return;
		}

		float totalShare = m_iActiveMenShare + m_iActiveWomenShare;
		float menPercent;
		float womenPercent;
		if (totalShare > 0)
		{
			menPercent = 100.0 * m_iActiveMenShare / totalShare;
			womenPercent = 100.0 * m_iActiveWomenShare / totalShare;
		}

		// string.Format resolves only %1-%9; wider diagnostics concatenate.
		string checkpoint = string.Format(
			"OnePointZeroOne Identity: READY schema=1 defaultMEN=%1 defaultWOMEN=%2 defaultMenPercent=%3 defaultWomenPercent=%4 hasDefaultPolicy=%5 menProfiles=%6 womenProfiles=%7 catalogs=%8",
			m_iActiveMenShare,
			m_iActiveWomenShare,
			menPercent,
			womenPercent,
			HasSelectionPolicy(DEFAULT_SELECTION_POLICY_KEY),
			m_aMenProfiles.Count(),
			m_aWomenProfiles.Count(),
			Catalogs.Count()
		);
		checkpoint += string.Format(
			" settingsOverride=%1 selectionPolicies=%2 runtimeOnly=1",
			m_bProfileOverrideActive,
			m_mSelectionPolicies.Count()
		);
		Print(checkpoint, level: LogLevel.DEBUG);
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

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		if (!m_bIsProxy && m_mPlayerConnections.Contains(playerId))
		{
			OPZO_PlayerConnectionState connection =
				m_mPlayerConnections.Get(playerId);
			if (connection)
			{
				UnbindPlayerConnection(
					playerId,
					connection.m_iConnectionGeneration
				);
			}
		}

		// The opaque identity mapping deliberately remains in m_mIdentities.
		super.OnPlayerDisconnected(playerId, cause, timeout);
	}

	override void OnPlayerKilled(notnull SCR_InstigatorContextData instigatorContextData)
	{
		super.OnPlayerKilled(instigatorContextData);
		if (m_bIsProxy || !m_bReady)
			return;

		MarkDeathObserved(
			instigatorContextData.GetVictimPlayerID(),
			instigatorContextData.GetVictimEntity()
		);
	}

	override void OnPlayerKilledHandled(
		int playerId,
		IEntity playerEntity,
		IEntity killerEntity,
		notnull Instigator instigator)
	{
		super.OnPlayerKilledHandled(playerId, playerEntity, killerEntity, instigator);
		if (m_bIsProxy || !m_bReady)
			return;

		MarkDeathObserved(playerId, playerEntity);
	}

	protected void MarkDeathObserved(int playerId, IEntity playerEntity)
	{
		if (playerId > 0 && playerEntity && m_PossessingManager)
		{
			IEntity mainEntity = m_PossessingManager.GetMainEntity(playerId);
			if (mainEntity && playerEntity != mainEntity)
				return;
		}

		string playerIdentityId = ResolveBoundPlayerIdentityId(playerId);
		if (playerIdentityId.IsEmpty()
			|| !m_mIdentities.Contains(playerIdentityId))
			playerIdentityId = "";

		if (playerIdentityId.IsEmpty()
			&& playerEntity
			&& m_mEntityIdentityIds.Contains(playerEntity))
		{
			playerIdentityId = m_mEntityIdentityIds.Get(playerEntity);
		}

		if (playerIdentityId.IsEmpty() || !m_mIdentities.Contains(playerIdentityId))
			return;

		OPZO_PlayerIdentityState state = m_mIdentities.Get(playerIdentityId);
		if (state)
		{
			state.m_bDeathObserved = true;
		}

		if (playerEntity)
			m_mEntityIdentityIds.Remove(playerEntity);
	}

	override bool PreparePlayerEntity_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnHandlerComponent handlerComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		if (!super.PreparePlayerEntity_S(requestComponent, handlerComponent, data, entity))
			return false;

		// Identity is deliberately not a spawn prerequisite. SaltLine and the
		// entity can arrive in either order; reconciliation applies the retained
		// profile once both are present.
		if (m_bIsProxy || !m_bReady || !requestComponent || !entity)
			return true;

		int playerId = requestComponent.GetPlayerId();
		if (RememberPlayerEntity(playerId, entity, true))
			ReconcilePlayerConnection(playerId);
		return true;
	}

	override void OnPlayerSpawnFinalize_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnHandlerComponent handlerComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		super.OnPlayerSpawnFinalize_S(requestComponent, handlerComponent, data, entity);
		if (m_bIsProxy || !m_bReady || !requestComponent || !entity)
			return;

		int playerId = requestComponent.GetPlayerId();
		if (RememberPlayerEntity(playerId, entity, true))
			ReconcilePlayerConnection(playerId);
	}

	static OPZO_BodyIdentityComponent GetInstance()
	{
		return s_Instance;
	}

	static bool IsRegisteredGarment(ResourceName prefab)
	{
		return s_Instance && s_Instance.m_aRegisteredGarments.Contains(prefab);
	}

	bool IsReady()
	{
		return m_bReady && !m_bIsProxy;
	}

	bool IsServerAuthoritative()
	{
		return !m_bIsProxy;
	}

	string GetStartupError()
	{
		return m_sStartupError;
	}

	int GetMenShare()
	{
		return m_iActiveMenShare;
	}

	int GetWomenShare()
	{
		return m_iActiveWomenShare;
	}

	// Host compositions may replace the default policy after OPZO has loaded
	// its authored/profile settings but before they bind any identities. This
	// changes selection only for previously unseen player and bot keys; retained
	// server-lifetime mappings keep the policy and profile selected originally.
	bool SetDefaultWomenPercentageForNewIdentities(
		int womenPercentage,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (m_bIsProxy || !m_bReady || !m_mSelectionPolicies)
		{
			rejectionReason =
				"identity service is not ready on the server authority";
			return false;
		}

		if (womenPercentage < 0 || womenPercentage > 100)
		{
			rejectionReason =
				"WOMEN percentage must be an integer in [0, 100]";
			return false;
		}
		int menPercentage = 100 - womenPercentage;

		OPZO_BodyIdentitySelectionPolicy defaultPolicy =
			new OPZO_BodyIdentitySelectionPolicy();
		defaultPolicy.PolicyKey = DEFAULT_SELECTION_POLICY_KEY;
		defaultPolicy.MenShare = menPercentage;
		defaultPolicy.WomenShare = womenPercentage;
		m_mSelectionPolicies.Set(DEFAULT_SELECTION_POLICY_KEY, defaultPolicy);
		m_iActiveMenShare = menPercentage;
		m_iActiveWomenShare = womenPercentage;

		return true;
	}

	static string GetDefaultSelectionPolicyKey()
	{
		return DEFAULT_SELECTION_POLICY_KEY;
	}

	bool HasDefaultSelectionPolicy()
	{
		return HasSelectionPolicy(DEFAULT_SELECTION_POLICY_KEY);
	}

	bool HasSelectionPolicy(string policyKey)
	{
		return m_bReady
			&& m_mSelectionPolicies
			&& m_mSelectionPolicies.Contains(policyKey)
			&& m_mSelectionPolicies.Get(policyKey) != null;
	}

	OPZO_BodyIdentitySelectionPolicy GetSelectionPolicy(string policyKey)
	{
		if (!HasSelectionPolicy(policyKey))
			return null;

		return m_mSelectionPolicies.Get(policyKey).CreateRuntimeCopy();
	}

	bool SetConnectionSelectionPolicy(int playerId, string policyKey)
	{
		if (m_bIsProxy
			|| !m_bReady
			|| playerId <= 0
			|| !HasSelectionPolicy(policyKey))
		{
			return false;
		}

		m_mConnectionSelectionPolicyKeys.Set(playerId, policyKey);
		return true;
	}

	string GetConnectionSelectionPolicyKey(int playerId)
	{
		if (m_mConnectionSelectionPolicyKeys
			&& m_mConnectionSelectionPolicyKeys.Contains(playerId))
		{
			return m_mConnectionSelectionPolicyKeys.Get(playerId);
		}

		return DEFAULT_SELECTION_POLICY_KEY;
	}

	int GetMenProfileCount()
	{
		return m_aMenProfiles.Count();
	}

	int GetWomenProfileCount()
	{
		return m_aWomenProfiles.Count();
	}

	int GetRetainedIdentityCount()
	{
		if (!m_mIdentities)
			return 0;

		return m_mIdentities.Count();
	}

	int GetRetainedBotIdentityCount()
	{
		if (!m_mBotIdentities)
			return 0;

		return m_mBotIdentities.Count();
	}

	int GetBoundPlayerConnectionCount()
	{
		if (!m_mPlayerConnections)
			return 0;

		return m_mPlayerConnections.Count();
	}

	bool BeginPlayerConnection(int playerId, int connectionGeneration)
	{
		if (m_bIsProxy
			|| !m_bReady
			|| playerId <= 0
			|| connectionGeneration <= 0)
		{
			return false;
		}

		if (m_mPlayerConnections.Contains(playerId))
		{
			OPZO_PlayerConnectionState existing =
				m_mPlayerConnections.Get(playerId);
			if (existing
				&& existing.m_iConnectionGeneration == connectionGeneration)
			{
				return true;
			}

			if (existing
				&& existing.m_iConnectionGeneration > connectionGeneration)
			{
				return false;
			}

			ReleasePlayerConnectionState(existing);
		}

		OPZO_PlayerConnectionState connection =
			new OPZO_PlayerConnectionState(playerId, connectionGeneration);
		m_mPlayerConnections.Set(playerId, connection);

		IEntity observedEntity;
		if (m_PossessingManager)
			observedEntity = m_PossessingManager.GetMainEntity(playerId);
		if (!observedEntity)
		{
			PlayerManager playerManager = GetGame().GetPlayerManager();
			if (playerManager)
				observedEntity = playerManager.GetPlayerControlledEntity(playerId);
		}
		if (observedEntity)
			RememberPlayerEntity(playerId, observedEntity, false);

		return true;
	}

	bool BindPlayerIdentity(
		int playerId,
		int connectionGeneration,
		int identityRevision,
		string playerIdentityId)
	{
		if (!IsOpaquePlayerIdentityIdValid(playerIdentityId)
			|| identityRevision <= 0
			|| !m_mPlayerConnections.Contains(playerId))
		{
			return false;
		}

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection
			|| connection.m_iConnectionGeneration != connectionGeneration)
		{
			return false;
		}

		if (identityRevision < connection.m_iIdentityRevision)
			return false;
		if (identityRevision == connection.m_iIdentityRevision)
		{
			return connection.m_sPlayerIdentityId == playerIdentityId
				&& ReconcilePlayerConnection(playerId);
		}

		if (!connection.m_sPlayerIdentityId.IsEmpty()
			&& connection.m_sPlayerIdentityId != playerIdentityId)
		{
			return false;
		}

		if (IsIdentityBoundElsewhere(
			playerId,
			connectionGeneration,
			playerIdentityId
		))
		{
			return false;
		}

		if (!EnsureIdentityForPolicy(
			playerIdentityId,
			GetConnectionSelectionPolicyKey(playerId)
		))
		{
			return false;
		}

		connection.m_sPlayerIdentityId = playerIdentityId;
		connection.m_iIdentityRevision = identityRevision;
		return ReconcilePlayerConnection(playerId);
	}

	bool RebindPlayerIdentity(
		int playerId,
		int connectionGeneration,
		int identityRevision,
		string previousIdentityId,
		string currentIdentityId)
	{
		if (!IsOpaquePlayerIdentityIdValid(previousIdentityId)
			|| !IsOpaquePlayerIdentityIdValid(currentIdentityId)
			|| previousIdentityId == currentIdentityId
			|| identityRevision <= 0
			|| !m_mPlayerConnections.Contains(playerId))
		{
			return false;
		}

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection
			|| connection.m_iConnectionGeneration != connectionGeneration)
		{
			return false;
		}

		if (identityRevision < connection.m_iIdentityRevision)
			return false;
		if (identityRevision == connection.m_iIdentityRevision)
		{
			return connection.m_sPlayerIdentityId == currentIdentityId
				&& ReconcilePlayerConnection(playerId);
		}

		if (connection.m_sPlayerIdentityId != previousIdentityId
			|| IsIdentityBoundElsewhere(
				playerId,
				connectionGeneration,
				currentIdentityId
			))
		{
			return false;
		}

		if (!MigrateRuntimeIdentity(previousIdentityId, currentIdentityId))
			return false;

		connection.m_sPlayerIdentityId = currentIdentityId;
		connection.m_iIdentityRevision = identityRevision;
		if (connection.m_Entity)
			m_mEntityIdentityIds.Set(connection.m_Entity, currentIdentityId);
		connection.m_LastAppliedEntity = null;
		connection.m_iLastAppliedIdentityRevision = 0;
		connection.m_iLastAppliedEntityRevision = 0;

		return ReconcilePlayerConnection(playerId);
	}

	bool UnbindPlayerConnection(int playerId, int connectionGeneration)
	{
		if (!m_mPlayerConnections.Contains(playerId))
			return true;

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection
			|| connection.m_iConnectionGeneration != connectionGeneration)
		{
			return false;
		}

		ReleasePlayerConnectionState(connection);
		return true;
	}

	bool BindPlayerEntity(
		int playerId,
		int connectionGeneration,
		IEntity entity,
		bool isSpawnEntity = false)
	{
		if (!m_mPlayerConnections.Contains(playerId))
			return false;

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection
			|| connection.m_iConnectionGeneration != connectionGeneration)
		{
			return false;
		}

		if (!RememberPlayerEntity(playerId, entity, isSpawnEntity))
			return false;

		return ReconcilePlayerConnection(playerId);
	}

	OPZO_PlayerConnectionState GetPlayerConnectionState(int playerId)
	{
		if (!m_mPlayerConnections.Contains(playerId))
			return null;

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection)
			return null;

		return connection.CreateRuntimeCopy();
	}

	// Creates a runtime mapping for a previously unseen opaque identity. The
	// caller owns the identity; OPZO owns only the cosmetic profile.
	bool EnsureIdentity(string stableBiIdentityId)
	{
		return EnsureIdentityForPolicy(
			stableBiIdentityId,
			DEFAULT_SELECTION_POLICY_KEY
		);
	}

	// Policy selection affects only a newly created mapping. An already retained
	// opaque identity remains stable even if a caller later supplies another policy.
	bool EnsureIdentityForPolicy(string stableBiIdentityId, string policyKey)
	{
		stableBiIdentityId = NormalizeOpaquePlayerIdentityId(stableBiIdentityId);
		if (m_bIsProxy
			|| !m_bReady
			|| stableBiIdentityId.IsEmpty()
			|| !IsOpaquePlayerIdentityUsable(stableBiIdentityId)
			|| !HasSelectionPolicy(policyKey))
			return false;

		if (m_mIdentities.Contains(stableBiIdentityId))
			return m_mIdentities.Get(stableBiIdentityId) != null;

		OPZO_BodyIdentitySelectionPolicy policy =
			m_mSelectionPolicies.Get(policyKey);
		OPZO_PlayerIdentityState selected =
			SelectNewIdentity(stableBiIdentityId, policy);
		if (!selected)
			return false;

		m_mIdentities.Set(stableBiIdentityId, selected);
		NotifyIdentityProfileSelected(stableBiIdentityId);
		return true;
	}

	OPZO_PlayerIdentityState GetIdentity(string stableBiIdentityId)
	{
		stableBiIdentityId = NormalizeOpaquePlayerIdentityId(stableBiIdentityId);
		if (!m_mIdentities
			|| stableBiIdentityId.IsEmpty()
			|| !IsOpaquePlayerIdentityUsable(stableBiIdentityId)
			|| !m_mIdentities.Contains(stableBiIdentityId))
			return null;

		OPZO_PlayerIdentityState state = m_mIdentities.Get(stableBiIdentityId);
		if (!state)
			return null;

		return state.CreateRuntimeCopy();
	}

	// Reserve the queued replacement before the host chooses a spawn prefab.
	OPZO_PlayerIdentityState GetPlayerSpawnIdentity(int playerId, bool reserve = true)
	{
		OPZO_PlayerConnectionState connection = m_mPlayerConnections.Get(playerId);
		if (!connection)
			return null;
		if (!reserve)
			return GetIdentity(connection.m_sPlayerIdentityId);

		connection.m_SpawnOutfit = ResolveSpawnIdentity(FindStoredIdentity(connection.m_sPlayerIdentityId));
		if (!connection.m_SpawnOutfit)
			return null;
		return connection.m_SpawnOutfit.CreateRuntimeCopy();
	}

	OPZO_IdentityProfileSelectedInvoker GetOnIdentityProfileSelected()
	{
		if (!m_OnIdentityProfileSelected)
			m_OnIdentityProfileSelected = new OPZO_IdentityProfileSelectedInvoker();

		return m_OnIdentityProfileSelected;
	}

	protected void NotifyIdentityProfileSelected(string playerIdentityId)
	{
		if (m_OnIdentityProfileSelected)
			m_OnIdentityProfileSelected.Invoke(playerIdentityId);
	}

	OPZO_GarmentReplacedInvoker GetOnGarmentReplaced()
	{
		return m_OnGarmentReplaced;
	}

	// Test-only death-boundary seam. Integration fixtures use this to reach the
	// normal BindPlayerEntity(..., isSpawnEntity: true) queued-reset consumption
	// path without killing a live Workbench player. Selection, character apply,
	// retained-state replacement and event notification remain production code.
	bool TestOnly_MarkQueuedResetDeathObserved(string stableBiIdentityId)
	{
		stableBiIdentityId = NormalizeOpaquePlayerIdentityId(stableBiIdentityId);
		if (m_bIsProxy || !m_bReady || stableBiIdentityId.IsEmpty()
			|| !m_mIdentities.Contains(stableBiIdentityId))
		{
			return false;
		}

		OPZO_PlayerIdentityState state =
			m_mIdentities.Get(stableBiIdentityId);
		if (!state || !state.m_bResetPending)
			return false;

		state.m_bDeathObserved = true;
		return true;
	}

	// Opaque display color, stored per retained identity for the host
	// integration. OPZO does not generate, interpret, validate or replicate
	// this value and has no opinion about its color space. It is retained and
	// released on exactly the same terms as the rest of the profile, so a
	// reconnect restores the same color and a process restart starts empty.
	bool TryGetProfileColor(string stableBiIdentityId, out int packedColor)
	{
		packedColor = 0;

		OPZO_PlayerIdentityState state = FindStoredIdentity(stableBiIdentityId);
		if (!state || !state.m_bProfileColorAssigned)
			return false;

		packedColor = state.m_iProfileColor;
		return true;
	}

	bool SetProfileColor(string stableBiIdentityId, int packedColor)
	{
		OPZO_PlayerIdentityState state = FindStoredIdentity(stableBiIdentityId);
		if (!state)
			return false;

		state.m_bProfileColorAssigned = true;
		state.m_iProfileColor = packedColor;
		return true;
	}

	// A profile selected or reselected by OPZO carries no color, so a consumer
	// can detect that a reset produced a new profile needing a new color.
	bool HasProfileColor(string stableBiIdentityId)
	{
		int packedColor;
		return TryGetProfileColor(stableBiIdentityId, packedColor);
	}

	protected OPZO_PlayerIdentityState FindStoredIdentity(
		string stableBiIdentityId)
	{
		stableBiIdentityId = NormalizeOpaquePlayerIdentityId(stableBiIdentityId);
		if (m_bIsProxy
			|| !m_bReady
			|| !m_mIdentities
			|| stableBiIdentityId.IsEmpty()
			|| !IsOpaquePlayerIdentityUsable(stableBiIdentityId)
			|| !m_mIdentities.Contains(stableBiIdentityId))
		{
			return null;
		}

		return m_mIdentities.Get(stableBiIdentityId);
	}

	bool ApplyIdentity(string stableBiIdentityId, IEntity character)
	{
		return ApplyStateToCharacter(FindStoredIdentity(stableBiIdentityId), character) != null;
	}

	bool ApplySpawnOutfit(int playerId, IEntity character)
	{
		if (!IsReady())
			return false;
		OPZO_PlayerConnectionState connection = m_mPlayerConnections.Get(playerId);
		if (!connection || !connection.m_SpawnOutfit)
			return true;
		if (ApplyStateToCharacter(connection.m_SpawnOutfit, character, true) != connection.m_SpawnOutfit)
			return false;
		connection.m_SpawnOutfit = null;
		return true;
	}

	// Server-owned bot keys use a separate store from player identity keys. The
	// caller owns the bot lifecycle and may retain this key while its physical
	// actor is absent or replaced.
	bool EnsureBotIdentity(string botKey)
	{
		return EnsureBotIdentityForPolicy(
			botKey,
			DEFAULT_SELECTION_POLICY_KEY
		);
	}

	// Policy selection affects only a previously unseen logical bot key.
	bool EnsureBotIdentityForPolicy(string botKey, string policyKey)
	{
		if (m_bIsProxy
			|| !m_bReady
			|| !m_mBotIdentities
			|| !IsBotIdentityKeyValid(botKey)
			|| !HasSelectionPolicy(policyKey))
			return false;

		if (m_mBotIdentities.Contains(botKey))
			return m_mBotIdentities.Get(botKey) != null;

		OPZO_BodyIdentitySelectionPolicy policy =
			m_mSelectionPolicies.Get(policyKey);
		OPZO_BotIdentityState selected =
			SelectNewBotIdentity(botKey, policy);
		if (!selected)
			return false;

		m_mBotIdentities.Set(botKey, selected);
		return true;
	}

	OPZO_BotIdentityState GetBotIdentity(string botKey)
	{
		if (!m_mBotIdentities
			|| !IsBotIdentityKeyValid(botKey)
			|| !m_mBotIdentities.Contains(botKey))
		{
			return null;
		}

		OPZO_BotIdentityState state = m_mBotIdentities.Get(botKey);
		if (!state)
			return null;

		return state.CreateRuntimeCopy();
	}

	bool ApplyBotIdentity(string botKey, IEntity character)
	{
		if (m_bIsProxy
			|| !m_bReady
			|| !m_mBotIdentities
			|| !IsBotIdentityKeyValid(botKey)
			|| !m_mBotIdentities.Contains(botKey))
		{
			return false;
		}

		return ApplyBotStateToCharacter(m_mBotIdentities.Get(botKey), character);
	}

	bool RetireBotIdentity(string botKey)
	{
		if (m_bIsProxy
			|| !m_bReady
			|| !m_mBotIdentities
			|| !IsBotIdentityKeyValid(botKey)
			|| !m_mBotIdentities.Contains(botKey))
		{
			return false;
		}

		m_mBotIdentities.Remove(botKey);
		return true;
	}

	OPZO_IdentityResetResult ResetIdentity(string stableBiIdentityId)
	{
		if (!IsOpaquePlayerIdentityUsable(stableBiIdentityId))
			return OPZO_IdentityResetResult.INVALID_ARGUMENT;

		if (m_bIsProxy || !m_bReady)
			return OPZO_IdentityResetResult.NOT_READY;

		OPZO_PlayerIdentityState current = m_mIdentities.Get(stableBiIdentityId);
		if (!current)
			return OPZO_IdentityResetResult.NOT_FOUND;

		if (!HasEligibleAlternative(current))
			return OPZO_IdentityResetResult.NO_ALTERNATIVE;

		if (current.m_RespawnIdentity && current.m_RespawnIdentity.m_sPlayerIdentityId != stableBiIdentityId)
			current.m_RespawnIdentity = null;
		current.m_bResetPending = true;
		if (IsCurrentlyDead(stableBiIdentityId))
			current.m_bDeathObserved = true;

		return OPZO_IdentityResetResult.QUEUED;
	}

	OPZO_IdentityResetReport ResetAllIdentities()
	{
		OPZO_IdentityResetReport report = new OPZO_IdentityResetReport();
		if (m_bIsProxy || !m_bReady)
		{
			report.m_iInvalid = 1;
			return report;
		}

		foreach (string stableBiIdentityId, OPZO_PlayerIdentityState state : m_mIdentities)
		{
			report.m_iRequested++;
			OPZO_IdentityResetResult result = ResetIdentity(stableBiIdentityId);
			switch (result)
			{
				case OPZO_IdentityResetResult.QUEUED:
					report.m_iQueued++;
					break;

				case OPZO_IdentityResetResult.NO_ALTERNATIVE:
					report.m_iNoAlternative++;
					break;

				default:
					report.m_iInvalid++;
					break;
			}
		}

		return report;
	}

	// Read-only invariant check intended for automated fixtures.
	bool ValidateIdentityStateForTesting(out array<string> errors)
	{
		errors = {};
		if (!m_bReady)
			errors.Insert("service is not ready");

		if (!m_mIdentities)
		{
			errors.Insert("runtime identity map is unavailable");
			return false;
		}

		foreach (string stableBiIdentityId, OPZO_PlayerIdentityState state : m_mIdentities)
		{
			if (NormalizeOpaquePlayerIdentityId(stableBiIdentityId) != stableBiIdentityId)
			{
				errors.Insert("runtime map contains an invalid opaque identity ID");
				continue;
			}

			if (!IsOpaquePlayerIdentityUsable(stableBiIdentityId))
			{
				errors.Insert("runtime map contains an unusable opaque identity ID");
				continue;
			}

			if (!state)
			{
				errors.Insert("runtime map contains a null identity state");
				continue;
			}

			if (state.m_sPlayerIdentityId != stableBiIdentityId
				|| state.m_sStableBiIdentityId != stableBiIdentityId)
				errors.Insert("runtime map key does not match the identity snapshot");

			OPZO_BodyIdentityProfile profile = FindProfile(state.m_eGender, state.m_sProfileId);
			if (!profile)
			{
				errors.Insert("runtime identity references an unknown gender/profile pair");
				continue;
			}

			if (profile.m_rHead != state.m_rHead || profile.m_rBody != state.m_rBody)
				errors.Insert("runtime identity resources do not match the sealed profile");

			if (state.m_bResetPending && !HasEligibleAlternative(state))
				errors.Insert("queued reset has no eligible replacement");
		}

		foreach (IEntity entity, string observedIdentityId : m_mEntityIdentityIds)
		{
			if (!entity || entity.IsDeleted())
				errors.Insert("entity observation references a missing or deleted entity");

			if (!m_mIdentities.Contains(observedIdentityId))
				errors.Insert("entity observation references an unknown identity mapping");


			bool hasCurrentBinding;
			foreach (int playerId, OPZO_PlayerConnectionState connection :
				m_mPlayerConnections)
			{
				if (connection
					&& connection.m_Entity == entity
					&& connection.m_sPlayerIdentityId == observedIdentityId)
				{
					hasCurrentBinding = true;
					break;
				}
			}
			if (!hasCurrentBinding)
				errors.Insert("entity observation survived release of its connection binding");
		}

		return errors.IsEmpty();
	}

	// Read-only appearance check intended for automated fixtures.
	bool ValidateAppliedIdentityForTesting(
		string stableBiIdentityId,
		IEntity character,
		out array<string> errors)
	{
		return ValidateAppliedIdentityReadOnly(stableBiIdentityId, character, errors);
	}

	// Read-only bot-state invariant check intended for automated fixtures.
	bool ValidateBotIdentityStateForTesting(out array<string> errors)
	{
		errors = {};
		if (!m_bReady)
			errors.Insert("service is not ready");

		if (!m_mBotIdentities)
		{
			errors.Insert("runtime bot identity map is unavailable");
			return false;
		}

		foreach (string botKey, OPZO_BotIdentityState state : m_mBotIdentities)
		{
			if (!IsBotIdentityKeyValid(botKey))
			{
				errors.Insert("runtime bot map contains an invalid bot key");
				continue;
			}

			if (!state)
			{
				errors.Insert("runtime bot map contains a null identity state");
				continue;
			}

			if (state.m_sBotKey != botKey)
				errors.Insert("runtime bot map key does not match the identity snapshot");

			OPZO_BodyIdentityProfile profile = FindProfile(state.m_eGender, state.m_sProfileId);
			if (!profile)
			{
				errors.Insert("runtime bot identity references an unknown gender/profile pair");
				continue;
			}

			if (profile.m_rHead != state.m_rHead || profile.m_rBody != state.m_rBody)
				errors.Insert("runtime bot identity resources do not match the sealed profile");
		}

		return errors.IsEmpty();
	}

	// Read-only bot appearance check intended for automated fixtures.
	bool ValidateAppliedBotIdentityForTesting(
		string botKey,
		IEntity character,
		out array<string> errors)
	{
		errors = {};
		if (!m_mBotIdentities
			|| !IsBotIdentityKeyValid(botKey)
			|| !m_mBotIdentities.Contains(botKey))
		{
			errors.Insert("bot key has no retained mapping");
			return false;
		}

		if (!character || character.IsDeleted())
		{
			errors.Insert("character is missing or deleted");
			return false;
		}

		OPZO_BotIdentityState state = m_mBotIdentities.Get(botKey);
		if (!state)
		{
			errors.Insert("retained bot identity state is null");
			return false;
		}

		SCR_CharacterIdentityComponent identityComponent = SCR_CharacterIdentityComponent.Cast(
			character.FindComponent(SCR_CharacterIdentityComponent)
		);
		if (!identityComponent)
		{
			errors.Insert("character has no SCR_CharacterIdentityComponent");
			return false;
		}

		Identity identity = identityComponent.GetIdentity();
		if (!identity)
		{
			errors.Insert("character identity is unavailable");
			return false;
		}

		VisualIdentity visualIdentity = identity.GetVisualIdentity();
		if (!visualIdentity)
		{
			errors.Insert("character visual identity is unavailable");
			return false;
		}

		if (visualIdentity.GetHead() != state.m_rHead)
			errors.Insert("applied head does not match the retained bot profile");

		OPZO_BodyIdentityProfile profile = FindProfile(state.m_eGender, state.m_sProfileId);
		if (visualIdentity.GetBody() != ResolveBody(profile, state.m_rBody, identityComponent))
			errors.Insert("applied body does not match the retained bot profile");

		if (profile && !OPZO_GarmentSwap.IsWearing(character, profile.m_aGarments))
			errors.Insert("a worn garment is not the retained bot profile's own");

		return errors.IsEmpty();
	}

	// Shared read-only invariant check retained as a public test seam above.
	protected bool ValidateAppliedIdentityReadOnly(
		string stableBiIdentityId,
		IEntity character,
		out array<string> errors)
	{
		errors = {};
		stableBiIdentityId = NormalizeOpaquePlayerIdentityId(stableBiIdentityId);
		if (!m_mIdentities
			|| stableBiIdentityId.IsEmpty()
			|| !IsOpaquePlayerIdentityUsable(stableBiIdentityId)
			|| !m_mIdentities.Contains(stableBiIdentityId))
		{
			errors.Insert("opaque player identity has no retained mapping");
			return false;
		}

		if (!character || character.IsDeleted())
		{
			errors.Insert("character is missing or deleted");
			return false;
		}

		OPZO_PlayerIdentityState state = m_mIdentities.Get(stableBiIdentityId);
		if (!state)
		{
			errors.Insert("retained identity state is null");
			return false;
		}

		SCR_CharacterIdentityComponent identityComponent = SCR_CharacterIdentityComponent.Cast(
			character.FindComponent(SCR_CharacterIdentityComponent)
		);
		if (!identityComponent)
		{
			errors.Insert("character has no SCR_CharacterIdentityComponent");
			return false;
		}

		Identity identity = identityComponent.GetIdentity();
		if (!identity)
		{
			errors.Insert("character identity is unavailable");
			return false;
		}

		VisualIdentity visualIdentity = identity.GetVisualIdentity();
		if (!visualIdentity)
		{
			errors.Insert("character visual identity is unavailable");
			return false;
		}

		if (identityComponent.m_OPZOWornOutfit && ResolveEntityIdentityId(character) == stableBiIdentityId)
			state = identityComponent.m_OPZOWornOutfit;
		if (visualIdentity.GetHead() != state.m_rHead)
			errors.Insert("applied head does not match the selected profile");

		OPZO_BodyIdentityProfile profile = FindProfile(state.m_eGender, state.m_sProfileId);
		if (visualIdentity.GetBody() != ResolveBody(profile, state.m_rBody, identityComponent))
			errors.Insert("applied body does not match the selected profile");

		if (profile && !OPZO_GarmentSwap.IsWearing(character, profile.m_aGarments))
			errors.Insert("a worn garment is not the retained profile's own");

		return errors.IsEmpty();
	}

	protected bool MigrateRuntimeIdentity(
		string previousIdentityId,
		string currentIdentityId)
	{
		if (!IsOpaquePlayerIdentityIdValid(previousIdentityId)
			|| !IsOpaquePlayerIdentityIdValid(currentIdentityId)
			|| previousIdentityId == currentIdentityId)
			return false;

		OPZO_PlayerIdentityState previousState;
		if (m_mIdentities.Contains(previousIdentityId))
			previousState = m_mIdentities.Get(previousIdentityId);

		OPZO_PlayerIdentityState currentState;
		if (m_mIdentities.Contains(currentIdentityId))
			currentState = m_mIdentities.Get(currentIdentityId);

		if (!previousState && !currentState)
			return false;

		// A returning account keeps its saved profile, color and selection policy.
		OPZO_PlayerIdentityState retainedState = currentState;
		if (!retainedState)
			retainedState = previousState;
		if (previousState && currentState)
		{
			// An in-flight reset can finish on the staged body after the key changes.
			if (!currentState.m_bResetPending)
				retainedState.m_RespawnIdentity = previousState.m_RespawnIdentity;
			retainedState.m_bResetPending =
				previousState.m_bResetPending || currentState.m_bResetPending;
			retainedState.m_bDeathObserved =
				previousState.m_bDeathObserved || currentState.m_bDeathObserved;
		}
		m_mIdentities.Remove(previousIdentityId);
		m_mIdentities.Remove(currentIdentityId);
		retainedState.m_sPlayerIdentityId = currentIdentityId;
		retainedState.m_sStableBiIdentityId = currentIdentityId;
		if (!currentState && retainedState.m_RespawnIdentity && retainedState.m_RespawnIdentity.m_sPlayerIdentityId == previousIdentityId)
		{
			retainedState.m_RespawnIdentity.m_sPlayerIdentityId = currentIdentityId;
			retainedState.m_RespawnIdentity.m_sStableBiIdentityId = currentIdentityId;
		}
		m_mIdentities.Set(currentIdentityId, retainedState);

		ref array<IEntity> reboundEntities = {};
		foreach (IEntity entity, string observedIdentityId : m_mEntityIdentityIds)
		{
			if (observedIdentityId == previousIdentityId)
				reboundEntities.Insert(entity);
		}
		foreach (IEntity entity : reboundEntities)
			m_mEntityIdentityIds.Set(entity, currentIdentityId);
		return true;
	}

	protected string ResolveBoundPlayerIdentityId(int playerId)
	{
		if (!m_mPlayerConnections.Contains(playerId))
			return "";

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection)
			return "";

		return connection.m_sPlayerIdentityId;
	}

	protected string ResolveEntityIdentityId(IEntity entity)
	{
		if (!entity || !m_mEntityIdentityIds.Contains(entity))
			return "";

		return m_mEntityIdentityIds.Get(entity);
	}

	protected bool RememberPlayerEntity(
		int playerId,
		IEntity entity,
		bool isSpawnEntity)
	{
		if (!entity
			|| entity.IsDeleted()
			|| !m_mPlayerConnections.Contains(playerId))
		{
			return false;
		}

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection)
			return false;

		if (connection.m_Entity != entity)
		{
			if (connection.m_Entity)
				m_mEntityIdentityIds.Remove(connection.m_Entity);
			connection.m_Entity = entity;
			connection.m_bEntityNeedsSpawnApplication = false;
			connection.m_iEntityRevision++;
			connection.m_LastAppliedEntity = null;
			connection.m_iLastAppliedIdentityRevision = 0;
			connection.m_iLastAppliedEntityRevision = 0;
		}
		if (isSpawnEntity)
			connection.m_bEntityNeedsSpawnApplication = true;
		return true;
	}

	protected bool ReconcilePlayerConnection(int playerId)
	{
		if (!m_mPlayerConnections.Contains(playerId))
			return false;

		OPZO_PlayerConnectionState connection =
			m_mPlayerConnections.Get(playerId);
		if (!connection)
			return false;

		if (connection.m_sPlayerIdentityId.IsEmpty() || !connection.m_Entity)
			return true;
		if (connection.m_Entity.IsDeleted())
		{
			m_mEntityIdentityIds.Remove(connection.m_Entity);
			connection.m_Entity = null;
			connection.m_iEntityRevision++;
			connection.m_LastAppliedEntity = null;
			return true;
		}

		if (!connection.m_bEntityNeedsSpawnApplication
			&& connection.m_LastAppliedEntity == connection.m_Entity
			&& connection.m_iLastAppliedIdentityRevision
				== connection.m_iIdentityRevision
			&& connection.m_iLastAppliedEntityRevision
				== connection.m_iEntityRevision)
		{
			return true;
		}

		string playerIdentityId = connection.m_sPlayerIdentityId;
		if (!EnsureIdentityForPolicy(
			playerIdentityId,
			GetConnectionSelectionPolicyKey(playerId)
		))
		{
			return false;
		}

		OPZO_PlayerIdentityState current = m_mIdentities.Get(playerIdentityId);
		if (!current)
			return false;

		OPZO_PlayerIdentityState stateToApply = current;
		if (connection.m_bEntityNeedsSpawnApplication)
		{
			stateToApply = GetWornOutfit(connection.m_Entity);
			if (!stateToApply)
				stateToApply = ResolveSpawnIdentity(current);
		}

		stateToApply = ApplyStateToCharacter(stateToApply, connection.m_Entity);
		if (!stateToApply)
		{
			PrintFormat(
				"OnePointZeroOne Identity: appearance application pending after apply failure playerId=%1 generation=%2 identityRevision=%3 entityRevision=%4",
				playerId,
				connection.m_iConnectionGeneration,
				connection.m_iIdentityRevision,
				connection.m_iEntityRevision,
				level: LogLevel.ERROR
			);
			return false;
		}

		if (connection.m_bEntityNeedsSpawnApplication)
		{
			current.m_bDeathObserved = false;
			stateToApply.m_bDeathObserved = false;
		}
		if (connection.m_bEntityNeedsSpawnApplication && stateToApply == current.m_RespawnIdentity)
		{
			current.m_RespawnIdentity = null;
			current.m_bResetPending = false;
			if (stateToApply.m_sPlayerIdentityId == playerIdentityId)
			{
				m_mIdentities.Set(playerIdentityId, stateToApply);
				NotifyIdentityProfileSelected(playerIdentityId);
			}
		}
		m_mEntityIdentityIds.Set(connection.m_Entity, playerIdentityId);
		connection.m_LastAppliedEntity = connection.m_Entity;
		connection.m_iLastAppliedIdentityRevision = connection.m_iIdentityRevision;
		connection.m_iLastAppliedEntityRevision = connection.m_iEntityRevision;
		connection.m_bEntityNeedsSpawnApplication = false;
		return true;
	}

	protected OPZO_PlayerIdentityState ResolveSpawnIdentity(OPZO_PlayerIdentityState current)
	{
		if (!current || !current.m_bResetPending)
			return current;

		// A respawn can be planned before the engine delivers the death callback.
		if (!current.m_bDeathObserved && !IsCurrentlyDead(current.m_sPlayerIdentityId))
			return current;

		current.m_bDeathObserved = true;
		if (!current.m_RespawnIdentity || current.m_RespawnIdentity.m_sPlayerIdentityId != current.m_sPlayerIdentityId)
			current.m_RespawnIdentity = SelectReplacement(current);
		return current.m_RespawnIdentity;
	}

	protected void ReleasePlayerConnectionState(
		OPZO_PlayerConnectionState connection)
	{
		if (!connection)
			return;

		ref array<IEntity> releasedEntities = {};
		foreach (IEntity entity, string observedIdentityId : m_mEntityIdentityIds)
		{
			if (entity == connection.m_Entity
				|| (!connection.m_sPlayerIdentityId.IsEmpty()
					&& observedIdentityId == connection.m_sPlayerIdentityId))
			{
				releasedEntities.Insert(entity);
			}
		}
		foreach (IEntity entity : releasedEntities)
			m_mEntityIdentityIds.Remove(entity);

		m_mConnectionSelectionPolicyKeys.Remove(connection.m_iPlayerId);
		m_mPlayerConnections.Remove(connection.m_iPlayerId);
	}

	protected bool IsIdentityBoundElsewhere(
		int playerId,
		int connectionGeneration,
		string playerIdentityId)
	{
		foreach (int connectedPlayerId, OPZO_PlayerConnectionState connection :
			m_mPlayerConnections)
		{
			if (!connection
				|| (connectedPlayerId == playerId
					&& connection.m_iConnectionGeneration
						== connectionGeneration))
			{
				continue;
			}

			if (connection.m_sPlayerIdentityId == playerIdentityId)
				return true;
		}

		return false;
	}

	static bool IsOpaquePlayerIdentityIdValid(string playerIdentityId)
	{
		return !playerIdentityId.IsEmpty()
			&& playerIdentityId.Length() <= MAX_PLAYER_IDENTITY_ID_LENGTH
			&& playerIdentityId.IndexOf("\t") < 0
			&& playerIdentityId.IndexOf("\r") < 0
			&& playerIdentityId.IndexOf("\n") < 0;
	}

	static bool IsBotIdentityKeyValid(string botKey)
	{
		return !botKey.IsEmpty()
			&& botKey.Length() <= MAX_BOT_KEY_LENGTH
			&& botKey.IndexOf(":") > 0
			&& botKey.IndexOf(" ") < 0
			&& botKey.IndexOf("\t") < 0
			&& botKey.IndexOf("\r") < 0
			&& botKey.IndexOf("\n") < 0;
	}

	// Compatibility normalization for existing direct profile APIs. It treats
	// the supplied value only as an opaque map key.
	protected static string NormalizeOpaquePlayerIdentityId(string stableBiIdentityId)
	{
		if (!IsOpaquePlayerIdentityIdValid(stableBiIdentityId))
			return "";

		return stableBiIdentityId;
	}

	protected bool IsOpaquePlayerIdentityUsable(string stableBiIdentityId)
	{
		return IsOpaquePlayerIdentityIdValid(stableBiIdentityId);
	}

	protected bool InitialiseService(IEntity owner)
	{
		if (m_bServiceInitialised)
			return m_bReady;

		m_bServiceInitialised = true;
		m_bReady = false;
		m_sStartupError = "";
		m_iActiveMenShare = DefaultMenShare;
		m_iActiveWomenShare = DefaultWomenShare;

		if (!LoadAndValidateSettings())
			return false;

		if (!LoadAndSealSelectionPolicies())
			return false;

		if (!LoadAndSealCatalogs())
			return false;

		m_PossessingManager = SCR_PossessingManagerComponent.Cast(
			owner.FindComponent(SCR_PossessingManagerComponent)
		);
		if (!m_PossessingManager)
			return RejectStartup("game mode has no SCR_PossessingManagerComponent");

		m_PossessingManager.GetOnPossessed().Insert(OnPlayerPossessionChanged);
		m_bReady = true;
		return true;
	}

	protected bool LoadAndSealSelectionPolicies()
	{
		m_mSelectionPolicies.Clear();

		if (m_iActiveMenShare > 0 || m_iActiveWomenShare > 0)
		{
			OPZO_BodyIdentitySelectionPolicy defaultPolicy =
				new OPZO_BodyIdentitySelectionPolicy();
			defaultPolicy.PolicyKey = DEFAULT_SELECTION_POLICY_KEY;
			defaultPolicy.MenShare = m_iActiveMenShare;
			defaultPolicy.WomenShare = m_iActiveWomenShare;
			m_mSelectionPolicies.Set(DEFAULT_SELECTION_POLICY_KEY, defaultPolicy);
		}

		if (!SelectionPolicies)
			SelectionPolicies = {};

		foreach (int policyIndex, OPZO_BodyIdentitySelectionPolicy authoredPolicy : SelectionPolicies)
		{
			if (!authoredPolicy)
			{
				return RejectStartup(string.Format(
					"selection policy %1 is null",
					policyIndex
				));
			}

			string rejectionReason;
			if (!OPZO_BodyIdentitySelector.ValidatePolicyKey(
				authoredPolicy.PolicyKey,
				rejectionReason
			))
			{
				return RejectStartup(string.Format(
					"selection policy %1 is invalid: %2",
					policyIndex,
					rejectionReason
				));
			}

			if (m_mSelectionPolicies.Contains(authoredPolicy.PolicyKey))
			{
				return RejectStartup(
					"selection policy key is registered more than once: "
					+ authoredPolicy.PolicyKey
				);
			}

			if (!OPZO_BodyIdentitySelector.ValidateShares(
				authoredPolicy.MenShare,
				authoredPolicy.WomenShare,
				rejectionReason
			))
			{
				return RejectStartup(string.Format(
					"selection policy '%1' shares are invalid: %2",
					authoredPolicy.PolicyKey,
					rejectionReason
				));
			}

			m_mSelectionPolicies.Set(
				authoredPolicy.PolicyKey,
				authoredPolicy.CreateRuntimeCopy()
			);
		}

		if (m_mSelectionPolicies.IsEmpty())
		{
			return RejectStartup(
				"relative gender shares are missing: configure global shares or at least one named selection policy"
			);
		}

		return true;
	}

	protected bool LoadAndValidateSettings()
	{
		if (UseProfileSettingsOverride && ProfileSettingsPath.IsEmpty())
			return RejectStartup("profile settings loading is enabled but its path is empty");

		if (UseProfileSettingsOverride && FileIO.FileExists(ProfileSettingsPath))
		{
			FileHandle file = FileIO.OpenFile(ProfileSettingsPath, FileMode.READ);
			if (!file)
				return RejectStartup("profile settings could not be opened: " + ProfileSettingsPath);

			int length = file.GetLength();
			file.Close();
			if (length <= 0 || length > MAX_SETTINGS_BYTES)
				return RejectStartup("profile settings size is invalid");

			OPZO_RuntimeSettings settings = new OPZO_RuntimeSettings();
			if (!settings.LoadFromFile(ProfileSettingsPath))
				return RejectStartup("profile settings JSON is invalid");

			if (settings.schemaVersion != OPZO_RuntimeSettings.SCHEMA_VERSION || !settings.genderShares)
				return RejectStartup("profile settings schema or required members are invalid");

			string profileRejectionReason;
			if (!OPZO_BodyIdentitySelector.ValidateShares(
				settings.genderShares.MEN,
				settings.genderShares.WOMEN,
				profileRejectionReason))
			{
				return RejectStartup("profile settings relative gender shares are invalid: " + profileRejectionReason);
			}

			m_iActiveMenShare = settings.genderShares.MEN;
			m_iActiveWomenShare = settings.genderShares.WOMEN;
			m_bProfileOverrideActive = true;
		}

		if (m_iActiveMenShare == 0 && m_iActiveWomenShare == 0)
			return true;

		string rejectionReason;
		if (!OPZO_BodyIdentitySelector.ValidateShares(
			m_iActiveMenShare,
			m_iActiveWomenShare,
			rejectionReason))
		{
			return RejectStartup("authored relative gender shares are invalid: " + rejectionReason);
		}

		return true;
	}

	protected bool LoadAndSealCatalogs()
	{
		m_aMenProfiles.Clear();
		m_aWomenProfiles.Clear();
		m_aRegisteredGarments.Clear();
		if (!Catalogs || Catalogs.IsEmpty())
			return RejectStartup("at least one consumer catalog must be configured");

		ref map<string, bool> catalogResources = new map<string, bool>();
		ref map<string, bool> profileIds = new map<string, bool>();
		foreach (int catalogIndex, OPZO_BodyIdentityCatalogRegistration registration : Catalogs)
		{
			if (!registration || registration.Catalog == "")
			{
				return RejectStartup(string.Format(
					"catalog registration %1 is null or has no resource",
					catalogIndex
				));
			}

			string catalogResource = registration.Catalog;
			if (catalogResources.Contains(catalogResource))
				return RejectStartup("catalog resource is registered more than once: " + catalogResource);
			catalogResources.Set(catalogResource, true);

			OPZO_BodyIdentityCatalog catalog =
				SCR_ConfigHelperT<OPZO_BodyIdentityCatalog>.GetConfigObject(registration.Catalog);
			if (!catalog)
			{
				return RejectStartup(
					"catalog could not be loaded or has the wrong root type: " + catalogResource
				);
			}

			if (catalog.m_sSchemaVersion != OPZO_BodyIdentityCatalog.SCHEMA_VERSION)
				return RejectStartup("catalog schema is unsupported: " + catalogResource);

			if (!catalog.m_aProfiles)
				return RejectStartup("catalog profile collection is missing: " + catalogResource);

			foreach (int profileIndex, OPZO_BodyIdentityProfile profile : catalog.m_aProfiles)
			{
				string profileReason;
				if (!ValidateProfile(profile, profileIds, profileReason))
				{
					return RejectStartup(string.Format(
						"catalog %1 profile %2 is invalid: %3",
						catalogResource,
						profileIndex,
						profileReason
					));
				}

				OPZO_BodyIdentityProfile sealedProfile = profile.CreateRuntimeCopy();
				foreach (ResourceName garment : sealedProfile.m_aGarments)
					m_aRegisteredGarments.Insert(garment);
				if (sealedProfile.m_eGender == OPZO_BodyIdentityGender.MEN)
					m_aMenProfiles.Insert(sealedProfile);
				else
					m_aWomenProfiles.Insert(sealedProfile);
			}
		}

		if (m_aMenProfiles.IsEmpty())
			return RejectStartup("MEN has no applicable profiles");

		if (m_aWomenProfiles.IsEmpty())
			return RejectStartup("WOMEN has no applicable profiles");

		string retainedStateReason;
		if (!ValidateRetainedRuntimeIdentities(retainedStateReason))
			return RejectStartup("retained runtime identity is incompatible: " + retainedStateReason);

		return true;
	}

	protected bool ValidateProfile(
		OPZO_BodyIdentityProfile profile,
		map<string, bool> profileIds,
		out string rejectionReason)
	{
		rejectionReason = "";
		if (!profile)
		{
			rejectionReason = "profile is null";
			return false;
		}

		if (profile.m_eGender != OPZO_BodyIdentityGender.MEN
			&& profile.m_eGender != OPZO_BodyIdentityGender.WOMEN)
		{
			rejectionReason = "gender must be MEN or WOMEN";
			return false;
		}

		if (profile.m_sProfileId.IsEmpty()
			|| profile.m_sProfileId.Length() > MAX_PROFILE_ID_LENGTH)
		{
			rejectionReason = "profile ID is empty or exceeds 64 characters";
			return false;
		}

		if (profile.m_sDisplayName.Length() > MAX_DISPLAY_NAME_LENGTH)
		{
			rejectionReason = "display name exceeds 128 characters";
			return false;
		}

		if (profileIds.Contains(profile.m_sProfileId))
		{
			rejectionReason = "duplicate global profile ID: " + profile.m_sProfileId;
			return false;
		}
		profileIds.Set(profile.m_sProfileId, true);

		if (!ValidateIdentityPrefabResource(profile.m_rHead, "head", rejectionReason))
			return false;

		if (!ValidateIdentityPrefabResource(profile.m_rBody, "body", rejectionReason))
			return false;

		if (!profile.m_rOutfitBody.IsEmpty() && !ValidateIdentityPrefabResource(profile.m_rOutfitBody, "outfit body", rejectionReason))
			return false;

		if (!profile.m_rSwimsuitBody.IsEmpty() && !ValidateIdentityPrefabResource(profile.m_rSwimsuitBody, "swimsuit body", rejectionReason))
			return false;

		if (profile.m_aGarments)
		{
			foreach (ResourceName garment : profile.m_aGarments)
			{
				if (!ValidateIdentityPrefabResource(garment, "garment", rejectionReason, validateWornModel: true))
					return false;
			}
		}

		return true;
	}

	protected bool ValidateIdentityPrefabResource(
		ResourceName resourceName,
		string kind,
		out string rejectionReason,
		bool validateWornModel = false)
	{
		rejectionReason = kind + " resource is empty, unresolved, or not a mesh-bearing entity prefab";
		if (resourceName.IsEmpty())
			return false;

		Resource prefab = Resource.Load(resourceName);
		IEntitySource entitySource = SCR_BaseContainerTools.FindEntitySource(prefab);
		if (!entitySource)
			return false;

		IEntityComponentSource mesh = SCR_BaseContainerTools.FindComponentSource(entitySource, "MeshObject");
		if (!mesh || !ValidateModel(mesh, "Object", resourceName, rejectionReason))
			return false;
		IEntityComponentSource cloth;
		if (validateWornModel)
			cloth = SCR_BaseContainerTools.FindComponentSource(entitySource, BaseLoadoutClothComponent);
		if (cloth && (!ValidateModel(cloth, "WornModel", resourceName, rejectionReason, true)
			|| !ValidateModel(cloth, "DeflatedModel", resourceName, rejectionReason, true)))
			return false;

		rejectionReason = "";
		return true;
	}

	protected bool ValidateModel(IEntityComponentSource source, string property, ResourceName prefab, out string reason, bool optional = false)
	{
		ResourceName model;
		source.Get(property, model);
		if (optional && model.IsEmpty())
			return true;
		Resource resource;
		if (!model.IsEmpty())
			resource = Resource.Load(model);
		if (resource && resource.IsValid() && resource.GetResource().ToVObject())
			return true;
		reason = string.Format("prefab %1 has an unavailable %2 mesh: %3", prefab, property, model);
		return false;
	}

	protected bool ValidateRetainedRuntimeIdentities(out string rejectionReason)
	{
		rejectionReason = "";
		foreach (string stableBiIdentityId, OPZO_PlayerIdentityState state : m_mIdentities)
		{
			if (NormalizeOpaquePlayerIdentityId(stableBiIdentityId) != stableBiIdentityId)
			{
				rejectionReason = "map key is not a usable opaque identity ID";
				return false;
			}

			if (!IsOpaquePlayerIdentityUsable(stableBiIdentityId))
			{
				rejectionReason = "map key is not usable by the runtime profile store";
				return false;
			}

			if (!state)
			{
				rejectionReason = "map key does not match its identity state";
				return false;
			}
			if (state.m_sPlayerIdentityId.IsEmpty()
				&& state.m_sStableBiIdentityId == stableBiIdentityId)
			{
				state.m_sPlayerIdentityId = stableBiIdentityId;
			}
			if (state.m_sStableBiIdentityId.IsEmpty()
				&& state.m_sPlayerIdentityId == stableBiIdentityId)
			{
				state.m_sStableBiIdentityId = stableBiIdentityId;
			}
			if (state.m_sPlayerIdentityId != stableBiIdentityId
				|| state.m_sStableBiIdentityId != stableBiIdentityId)
			{
				rejectionReason = "map key does not match its identity state";
				return false;
			}

			OPZO_BodyIdentityProfile profile = FindProfile(
				state.m_eGender,
				state.m_sProfileId
			);
			if (!profile)
			{
				rejectionReason =
					"unknown retained profile ID '" + state.m_sProfileId + "'";
				return false;
			}

			if (profile.m_rHead != state.m_rHead || profile.m_rBody != state.m_rBody)
			{
				rejectionReason =
					"retained profile resources changed for '" + state.m_sProfileId + "'";
				return false;
			}

			if (state.m_bResetPending && !HasEligibleAlternative(state))
			{
				rejectionReason =
					"queued reset has no eligible replacement for '" + state.m_sProfileId + "'";
				return false;
			}
			state.m_RespawnIdentity = null;
		}

		foreach (string botKey, OPZO_BotIdentityState state : m_mBotIdentities)
		{
			if (!IsBotIdentityKeyValid(botKey))
			{
				rejectionReason = "bot map key is invalid";
				return false;
			}

			if (!state || state.m_sBotKey != botKey)
			{
				rejectionReason = "bot map key does not match its identity state";
				return false;
			}

			OPZO_BodyIdentityProfile profile = FindProfile(
				state.m_eGender,
				state.m_sProfileId
			);
			if (!profile)
			{
				rejectionReason =
					"unknown retained bot profile ID '" + state.m_sProfileId + "'";
				return false;
			}

			if (profile.m_rHead != state.m_rHead || profile.m_rBody != state.m_rBody)
			{
				rejectionReason =
					"retained bot profile resources changed for '" + state.m_sProfileId + "'";
				return false;
			}
		}

		return true;
	}

	protected OPZO_PlayerIdentityState SelectNewIdentity(
		string stableBiIdentityId,
		OPZO_BodyIdentitySelectionPolicy policy)
	{
		if (!policy)
			return null;

		int total = policy.MenShare + policy.WomenShare;
		OPZO_BodyIdentityGender gender;
		string rejectionReason;
		if (!OPZO_BodyIdentitySelector.TrySelectGender(
			policy.MenShare,
			policy.WomenShare,
			Math.RandomInt(0, total),
			gender,
			rejectionReason))
		{
			PrintFormat(
				"OnePointZeroOne Identity: gender selection failed reason='%1'",
				rejectionReason,
				level: LogLevel.ERROR
			);
			return null;
		}

		array<ref OPZO_BodyIdentityProfile> profiles = GetProfiles(gender);
		int profileIndex = OPZO_BodyIdentitySelector.SelectProfileIndex(
			profiles.Count(),
			Math.RandomInt(0, profiles.Count())
		);
		if (profileIndex < 0)
			return null;

		return CreateState(stableBiIdentityId, profiles[profileIndex], policy);
	}

	protected OPZO_BotIdentityState SelectNewBotIdentity(
		string botKey,
		OPZO_BodyIdentitySelectionPolicy policy)
	{
		if (!policy)
			return null;

		int total = policy.MenShare + policy.WomenShare;
		OPZO_BodyIdentityGender gender;
		string rejectionReason;
		if (!OPZO_BodyIdentitySelector.TrySelectGender(
			policy.MenShare,
			policy.WomenShare,
			Math.RandomInt(0, total),
			gender,
			rejectionReason))
		{
			PrintFormat(
				"OnePointZeroOne Bot Identity: gender selection failed reason='%1'",
				rejectionReason,
				level: LogLevel.ERROR
			);
			return null;
		}

		array<ref OPZO_BodyIdentityProfile> profiles = GetProfiles(gender);
		int profileIndex = OPZO_BodyIdentitySelector.SelectProfileIndex(
			profiles.Count(),
			Math.RandomInt(0, profiles.Count())
		);
		if (profileIndex < 0)
			return null;

		return CreateBotState(botKey, profiles[profileIndex], policy);
	}

	protected OPZO_PlayerIdentityState SelectReplacement(OPZO_PlayerIdentityState current)
	{
		if (!current || !HasEligibleAlternative(current))
			return null;

		OPZO_BodyIdentitySelectionPolicy policy =
			GetSelectionPolicySnapshot(current);
		if (!policy)
			return null;

		int total = policy.MenShare + policy.WomenShare;
		OPZO_BodyIdentityGender selectedGender;
		string rejectionReason;
		if (!OPZO_BodyIdentitySelector.TrySelectGender(
			policy.MenShare,
			policy.WomenShare,
			Math.RandomInt(0, total),
			selectedGender,
			rejectionReason))
		{
			return null;
		}

		array<ref OPZO_BodyIdentityProfile> selectedProfiles = GetProfiles(selectedGender);
		OPZO_BodyIdentityProfile selectedProfile;
		if (selectedGender != current.m_eGender)
		{
			selectedProfile = selectedProfiles[Math.RandomInt(0, selectedProfiles.Count())];
		}
		else if (selectedProfiles.Count() > 1)
		{
			int oldIndex = FindProfileIndex(selectedProfiles, current.m_sProfileId);
			int draw = Math.RandomInt(0, selectedProfiles.Count() - 1);
			if (oldIndex >= 0 && draw >= oldIndex)
				draw++;
			selectedProfile = selectedProfiles[draw];
		}
		else
		{
			OPZO_BodyIdentityGender otherGender = OPZO_BodyIdentityGender.MEN;
			int otherShare = policy.MenShare;
			if (current.m_eGender == OPZO_BodyIdentityGender.MEN)
			{
				otherGender = OPZO_BodyIdentityGender.WOMEN;
				otherShare = policy.WomenShare;
			}

			if (otherShare <= 0)
				return null;

			array<ref OPZO_BodyIdentityProfile> otherProfiles = GetProfiles(otherGender);
			selectedProfile = otherProfiles[Math.RandomInt(0, otherProfiles.Count())];
		}

		if (!selectedProfile || selectedProfile.m_sProfileId == current.m_sProfileId)
			return null;

		OPZO_PlayerIdentityState replacement = CreateState(
			current.m_sPlayerIdentityId,
			selectedProfile,
			policy
		);
		replacement.m_bDeathObserved = current.m_bDeathObserved;
		return replacement;
	}

	protected bool HasEligibleAlternative(OPZO_PlayerIdentityState current)
	{
		if (!current)
			return false;

		OPZO_BodyIdentitySelectionPolicy policy =
			GetSelectionPolicySnapshot(current);
		if (!policy)
			return false;

		if (policy.MenShare > 0)
		{
			foreach (OPZO_BodyIdentityProfile profile : m_aMenProfiles)
			{
				if (profile.m_sProfileId != current.m_sProfileId)
					return true;
			}
		}

		if (policy.WomenShare > 0)
		{
			foreach (OPZO_BodyIdentityProfile profile : m_aWomenProfiles)
			{
				if (profile.m_sProfileId != current.m_sProfileId)
					return true;
			}
		}

		return false;
	}

	protected OPZO_PlayerIdentityState CreateState(
		string stableBiIdentityId,
		OPZO_BodyIdentityProfile profile,
		OPZO_BodyIdentitySelectionPolicy policy)
	{
		if (!profile || !policy)
			return null;

		OPZO_PlayerIdentityState state = new OPZO_PlayerIdentityState();
		state.m_sPlayerIdentityId = stableBiIdentityId;
		state.m_sStableBiIdentityId = stableBiIdentityId;
		state.m_eGender = profile.m_eGender;
		state.m_sProfileId = profile.m_sProfileId;
		state.m_sDisplayName = profile.m_sDisplayName;
		state.m_rHead = profile.m_rHead;
		state.m_rBody = profile.m_rBody;
		state.m_rHair = profile.m_rHair;
		state.m_sSelectionPolicyKey = policy.PolicyKey;
		state.m_iMenShareAtSelection = policy.MenShare;
		state.m_iWomenShareAtSelection = policy.WomenShare;
		return state;
	}

	protected OPZO_BotIdentityState CreateBotState(
		string botKey,
		OPZO_BodyIdentityProfile profile,
		OPZO_BodyIdentitySelectionPolicy policy)
	{
		if (!profile || !policy)
			return null;

		OPZO_BotIdentityState state = new OPZO_BotIdentityState();
		state.m_sBotKey = botKey;
		state.m_sFirstName = profile.m_sBotFirstName;
		state.m_eGender = profile.m_eGender;
		state.m_sProfileId = profile.m_sProfileId;
		state.m_sDisplayName = profile.m_sDisplayName;
		state.m_rHead = profile.m_rHead;
		state.m_rBody = profile.m_rBody;
		state.m_rHair = profile.m_rHair;
		state.m_sSelectionPolicyKey = policy.PolicyKey;
		state.m_iMenShareAtSelection = policy.MenShare;
		state.m_iWomenShareAtSelection = policy.WomenShare;
		return state;
	}

	protected OPZO_BodyIdentitySelectionPolicy GetSelectionPolicySnapshot(
		OPZO_PlayerIdentityState state)
	{
		if (!state)
			return null;

		string rejectionReason;
		if (OPZO_BodyIdentitySelector.ValidatePolicyKey(
				state.m_sSelectionPolicyKey,
				rejectionReason
			)
			&& OPZO_BodyIdentitySelector.ValidateShares(
				state.m_iMenShareAtSelection,
				state.m_iWomenShareAtSelection,
				rejectionReason
			))
		{
			OPZO_BodyIdentitySelectionPolicy snapshot =
				new OPZO_BodyIdentitySelectionPolicy();
			snapshot.PolicyKey = state.m_sSelectionPolicyKey;
			snapshot.MenShare = state.m_iMenShareAtSelection;
			snapshot.WomenShare = state.m_iWomenShareAtSelection;
			return snapshot;
		}

		if (!m_mSelectionPolicies.Contains(DEFAULT_SELECTION_POLICY_KEY))
			return null;

		return m_mSelectionPolicies
			.Get(DEFAULT_SELECTION_POLICY_KEY)
			.CreateRuntimeCopy();
	}

	protected array<ref OPZO_BodyIdentityProfile> GetProfiles(OPZO_BodyIdentityGender gender)
	{
		if (gender == OPZO_BodyIdentityGender.MEN)
			return m_aMenProfiles;

		if (gender == OPZO_BodyIdentityGender.WOMEN)
			return m_aWomenProfiles;

		return null;
	}

	protected int FindProfileIndex(
		array<ref OPZO_BodyIdentityProfile> profiles,
		string profileId)
	{
		foreach (int index, OPZO_BodyIdentityProfile profile : profiles)
		{
			if (profile && profile.m_sProfileId == profileId)
				return index;
		}

		return -1;
	}

	protected OPZO_BodyIdentityProfile FindProfile(
		OPZO_BodyIdentityGender gender,
		string profileId)
	{
		array<ref OPZO_BodyIdentityProfile> profiles = GetProfiles(gender);
		if (!profiles)
			return null;

		int index = FindProfileIndex(profiles, profileId);
		if (index < 0)
			return null;

		return profiles[index];
	}

	// A character that already wears any profile's outfit body gets the outfit
	// body of the profile it is given; any other character gets `body`.
	protected ResourceName ResolveBody(OPZO_BodyIdentityProfile profile, ResourceName body, CharacterIdentityComponent component)
	{
		if (!profile || profile.m_rOutfitBody.IsEmpty() || !component || !component.GetIdentity())
			return body;

		VisualIdentity visual = component.GetIdentity().GetVisualIdentity();
		if (!visual || visual.GetBody().IsEmpty())
			return body;

		foreach (OPZO_BodyIdentityProfile other : GetProfiles(profile.m_eGender))
		{
			if (other.m_rOutfitBody == visual.GetBody())
				return profile.m_rOutfitBody;
		}
		return body;
	}

	protected OPZO_PlayerIdentityState GetWornOutfit(IEntity character)
	{
		SCR_CharacterIdentityComponent component = SCR_CharacterIdentityComponent.Cast(character.FindComponent(SCR_CharacterIdentityComponent));
		if (component)
			return component.m_OPZOWornOutfit;
		return null;
	}

	protected OPZO_PlayerIdentityState ApplyStateToCharacter(
		OPZO_PlayerIdentityState state,
		IEntity character,
		bool bindOutfit = false)
	{
		if (!state || !character || character.IsDeleted())
			return null;

		SCR_CharacterIdentityComponent component = SCR_CharacterIdentityComponent.Cast(character.FindComponent(SCR_CharacterIdentityComponent));
		if (!component)
			return null;
		if (component.m_OPZOWornOutfit && component.m_OPZOWornOutfit.m_eGender != state.m_eGender)
			state = component.m_OPZOWornOutfit;
		OPZO_BodyIdentityProfile profile = FindProfile(state.m_eGender, state.m_sProfileId);
		if (!ApplyVisualIdentityToCharacter(state.m_rHead, ResolveBody(profile, state.m_rBody, component), component))
			return null;
		if (bindOutfit || component.m_OPZOWornOutfit)
			component.m_OPZOWornOutfit = state;
		ScheduleWornIdentity(state.m_rHair, profile, character);
		return state;
	}

	protected bool ApplyBotStateToCharacter(
		OPZO_BotIdentityState state,
		IEntity character)
	{
		if (!state || !character || character.IsDeleted())
			return false;

		SCR_CharacterIdentityComponent component = SCR_CharacterIdentityComponent.Cast(character.FindComponent(SCR_CharacterIdentityComponent));
		OPZO_BodyIdentityProfile profile = FindProfile(state.m_eGender, state.m_sProfileId);
		if (!ApplyVisualIdentityToCharacter(state.m_rHead, ResolveBody(profile, state.m_rBody, component), component))
			return false;
		if (!state.m_sFirstName.IsEmpty())
		{
			SCR_ExtendedCharacterIdentityComponent names = SCR_ExtendedCharacterIdentityComponent.Cast(
				character.FindComponent(SCR_ExtendedCharacterIdentityComponent));
			if (!names)
				return false;
			if (state.m_sSurname.IsEmpty())
				state.m_sSurname = PickBotSurname(character, state.m_sFirstName);
			if (state.m_sSurname.IsEmpty())
				return false;
			names.MS_SetBotName(component, state.m_sFirstName, state.m_sSurname);
		}
		ScheduleWornIdentity(state.m_rHair, profile, character);
		return true;
	}

	protected string PickBotSurname(IEntity owner, string firstName)
	{
		SCR_ChimeraCharacter character = SCR_ChimeraCharacter.Cast(owner);
		if (!character)
			return "";
		Faction faction = character.GetFaction();
		if (!faction || !faction.GetFactionIdentity())
			return "";
		SocialIdentity names = faction.GetFactionIdentity().GetSocialIdentities();
		if (!names)
			return "";

		set<string> taken = SCR_ExtendedCharacterIdentityComponent.MS_OccupiedNames(owner, firstName);
		foreach (OPZO_BotIdentityState bot : m_mBotIdentities)
		{
			if (bot.m_sFirstName == firstName && !bot.m_sSurname.IsEmpty())
				taken.Insert(bot.m_sSurname);
		}

		string draw = names.GetRandomSurname();
		if (!taken.Contains(draw))
			return draw;
		array<string> available = {};
		for (int i = 0; true; i++)
		{
			string surname = names.GetSurname(i);
			if (surname.IsEmpty()) break;
			if (!taken.Contains(surname)) available.Insert(surname);
		}
		if (available.IsEmpty()) return draw;
		return available.GetRandomElement();
	}

	// Identity hair and garments are worn items, so they go through the
	// inventory rather than the visual identity. Deferred so the freshly bound
	// character's storages finish initializing first. A character that already
	// wears authored hair refuses the insert, which is the intended precedence.
	protected void ScheduleWornIdentity(ResourceName hair, OPZO_BodyIdentityProfile profile, IEntity character)
	{
		bool hasGarments = profile && profile.m_aGarments && !profile.m_aGarments.IsEmpty();
		if ((hair.IsEmpty() && !hasGarments) || !character || character.IsDeleted() || !GetGame())
			return;

		GetGame().GetCallqueue().CallLater(EquipWornIdentity, 500, false, hair, profile, character);
	}

	protected void EquipWornIdentity(ResourceName hair, OPZO_BodyIdentityProfile profile, IEntity character)
	{
		if (!m_bReady || !profile || !character || character.IsDeleted())
			return;

		CharacterIdentityComponent component = CharacterIdentityComponent.Cast(character.FindComponent(CharacterIdentityComponent));
		if (!component)
			return;
		Identity identity = component.GetIdentity();
		if (!identity)
			return;
		VisualIdentity visual = identity.GetVisualIdentity();
		if (!visual || visual.GetHead() != profile.m_rHead || visual.GetBody() != ResolveBody(profile, profile.m_rBody, component))
			return;

		OPZO_GarmentSwap.Start(character, profile.m_aGarments, m_OnGarmentReplaced);

		if (hair.IsEmpty())
			return;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(
			character.FindComponent(InventoryStorageManagerComponent)
		);
		if (!inventory)
			return;

		inventory.TrySpawnPrefabToStorage(
			hair,
			null,
			-1,
			EStoragePurpose.PURPOSE_LOADOUT_PROXY
		);
	}

	protected bool ApplyVisualIdentityToCharacter(
		ResourceName head,
		ResourceName body,
		SCR_CharacterIdentityComponent identityComponent)
	{
		if (!identityComponent)
			return false;

		Identity identity = identityComponent.GetIdentity();
		if (!identity)
			return false;

		VisualIdentity visualIdentity = identity.GetVisualIdentity();
		if (!visualIdentity)
			return false;

		if (visualIdentity.GetBody() != body || visualIdentity.GetHead() != head)
		{
			visualIdentity.SetBody(body);
			visualIdentity.SetHead(head);
			identity.SetVisualIdentity(visualIdentity);
			identityComponent.SetIdentity(identity);
			identityComponent.CommitChanges();
		}

		Identity appliedIdentity = identityComponent.GetIdentity();
		if (!appliedIdentity)
			return false;

		VisualIdentity appliedVisualIdentity = appliedIdentity.GetVisualIdentity();
		return appliedVisualIdentity
			&& appliedVisualIdentity.GetBody() == body
			&& appliedVisualIdentity.GetHead() == head;
	}

	protected void OnPlayerPossessionChanged(
		int playerId,
		IEntity controlledEntity,
		IEntity mainEntity,
		bool isPossessing)
	{
		if (m_bIsProxy || !m_bReady)
			return;

		if (!m_mPlayerConnections.Contains(playerId))
			return;

		// A possessed character becomes the cosmetic target. Turrets, vehicles,
		// and other non-character entities keep the profile on the main body.
		IEntity target = mainEntity;
		if (isPossessing
			&& controlledEntity
			&& controlledEntity.FindComponent(SCR_CharacterIdentityComponent))
		{
			target = controlledEntity;
		}
		else if (!target)
		{
			target = controlledEntity;
		}

		if (!target || target.IsDeleted())
			return;

		RememberPlayerEntity(playerId, target, false);
		ReconcilePlayerConnection(playerId);
	}

	protected OPZO_PlayerConnectionState FindPlayerConnection(string playerIdentityId)
	{
		foreach (OPZO_PlayerConnectionState connection : m_mPlayerConnections)
		{
			if (connection && connection.m_sPlayerIdentityId == playerIdentityId)
				return connection;
		}
		return null;
	}

	protected bool IsCurrentlyDead(string stableBiIdentityId)
	{
		OPZO_PlayerConnectionState connection = FindPlayerConnection(stableBiIdentityId);
		if (!connection || !m_PossessingManager)
			return false;
		IEntity mainEntity = m_PossessingManager.GetMainEntity(connection.m_iPlayerId);
		if (!mainEntity || mainEntity.IsDeleted())
			return false;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(mainEntity);
		if (damage && damage.IsDestroyed())
			return true;

		SCR_CharacterControllerComponent controller =
			SCR_CharacterControllerComponent.Cast(
				mainEntity.FindComponent(SCR_CharacterControllerComponent)
			);
		return controller && controller.GetLifeState() == ECharacterLifeState.DEAD;
	}

	protected bool RejectStartup(string reason)
	{
		m_sStartupError = reason;
		m_bReady = false;
		PrintFormat(
			"OnePointZeroOne Identity: FATAL startup preflight failed reason='%1'",
			reason,
			level: LogLevel.ERROR
		);

		if (!m_bAbortScheduled && GetGame())
		{
			m_bAbortScheduled = true;
			GetGame().GetCallqueue().CallLater(AbortStartup, 0, false);
		}

		return false;
	}

	protected void AbortStartup()
	{
		if (m_bAbortRequested)
			return;

		m_bAbortRequested = true;
		OPZO_StartupFailure.Abort(m_sStartupError);
	}

	protected void Cleanup()
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(AbortStartup);
			GetGame().GetCallqueue().Remove(EquipWornIdentity);
		}

		if (m_PossessingManager)
			m_PossessingManager.GetOnPossessed().Remove(OnPlayerPossessionChanged);

		m_PossessingManager = null;
		m_mConnectionSelectionPolicyKeys.Clear();
		m_mPlayerConnections.Clear();
		m_mEntityIdentityIds.Clear();
		m_mIdentities = null;
		m_mBotIdentities = null;
		m_aMenProfiles.Clear();
		m_aWomenProfiles.Clear();
		m_aRegisteredGarments.Clear();
		m_mSelectionPolicies.Clear();
		m_bReady = false;
		if (s_Instance == this)
			s_Instance = null;
	}
}
