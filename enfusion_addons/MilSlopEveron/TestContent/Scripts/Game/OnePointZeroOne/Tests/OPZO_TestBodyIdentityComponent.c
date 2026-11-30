[ComponentEditorProps(category: "GameScripted/OnePointZeroOne/Testing", description: "Test-only identity service adapter for listen-server and PeerTool identity placeholders.")]
class OPZO_TestBodyIdentityComponentClass : OPZO_BodyIdentityComponentClass
{
}

// Test-only adapter that stands in for SaltLine in isolated OPZO fixtures. It
// resolves the Workbench identity, supplies a connection generation/revision,
// and calls OPZO's opaque bind/rebind API. Production OPZO never performs this
// resolution itself.
class OPZO_TestBodyIdentityComponent : OPZO_BodyIdentityComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Inject one post-prepare appearance mismatch immediately before finalization so tests can prove finalization reconciles the current binding.", category: "OnePointZeroOne/Testing")]
	protected bool m_bInjectFinalizeMismatchForTesting;

	protected bool m_bFinalizeMismatchInjected;
	protected bool m_bFinalizeMismatchRemained;
	protected static int s_iNextTestConnectionGeneration = 100000;
	protected ref map<int, int> m_mTestConnectionGenerations = new map<int, int>();
	protected ref map<int, int> m_mTestIdentityRevisions = new map<int, int>();
	protected ref map<int, string> m_mTestIdentityIds = new map<int, string>();

	override void OnPlayerConnected(int playerId)
	{
		super.OnPlayerConnected(playerId);
		EnsureTestConnection(playerId);
		SynchronizeTestIdentity(playerId);
	}

	override void OnPlayerAuditSuccess(int playerId)
	{
		super.OnPlayerAuditSuccess(playerId);
		SynchronizeTestIdentity(playerId);
	}

	override void OnPlayerAuditRevived(int playerId)
	{
		super.OnPlayerAuditRevived(playerId);
		SynchronizeTestIdentity(playerId);
	}

	override void OnPlayerDisconnected(int playerId, KickCauseCode cause, int timeout)
	{
		super.OnPlayerDisconnected(playerId, cause, timeout);
		m_mTestConnectionGenerations.Remove(playerId);
		m_mTestIdentityRevisions.Remove(playerId);
		m_mTestIdentityIds.Remove(playerId);
	}

	override void OnPlayerSpawnFinalize_S(
		SCR_SpawnRequestComponent requestComponent,
		SCR_SpawnHandlerComponent handlerComponent,
		SCR_SpawnData data,
		IEntity entity)
	{
		bool injectedThisCall;
		if (m_bInjectFinalizeMismatchForTesting
			&& !m_bFinalizeMismatchInjected
			&& requestComponent
			&& entity)
		{
			// Probe the retained binding even when the engine identity is unavailable.
			string stableBiIdentityId =
				ResolveBoundPlayerIdentityId(requestComponent.GetPlayerId());
			OPZO_PlayerIdentityState state = GetIdentity(stableBiIdentityId);
			if (state
				&& OverwriteWithDifferentProfileForTesting(
					entity,
					state
				))
			{
				m_bFinalizeMismatchInjected = true;
				injectedThisCall = true;
				Print(
					"OnePointZeroOne Validation: FINALIZE_MISMATCH_INJECTED afterPrepare=1"
				);
			}
		}

		super.OnPlayerSpawnFinalize_S(
			requestComponent,
			handlerComponent,
			data,
			entity
		);

		if (!injectedThisCall)
			return;

		string stableBiIdentityId =
			ResolveBoundPlayerIdentityId(requestComponent.GetPlayerId());
		array<string> errors;
		m_bFinalizeMismatchRemained =
			!ValidateAppliedIdentityReadOnly(stableBiIdentityId, entity, errors);
		PrintFormat(
			"OnePointZeroOne Validation: FINALIZE_RECONCILIATION_PROBE mismatchRemained=%1",
			m_bFinalizeMismatchRemained
		);
	}

	bool WasFinalizeMismatchInjectedForTesting()
	{
		return m_bFinalizeMismatchInjected;
	}

	bool DidFinalizeMismatchRemainForTesting()
	{
		return m_bFinalizeMismatchRemained;
	}

	bool ResolveConnectionIdentityForTesting(
		int playerId,
		IEntity contextEntity,
		out string playerIdentityId)
	{
		int generation = EnsureTestConnection(playerId);
		if (generation <= 0)
		{
			playerIdentityId = "";
			return false;
		}
		if (contextEntity
			&& !BindPlayerEntity(playerId, generation, contextEntity, false))
		{
			playerIdentityId = "";
			return false;
		}

		SynchronizeTestIdentity(playerId);
		playerIdentityId = ResolveBoundPlayerIdentityId(playerId);
		return !playerIdentityId.IsEmpty();
	}

	protected string ResolveTestAuthorityIdentityId(int playerId)
	{
		if (playerId <= 0 || !Replication.IsServer())
			return "";

		UUID stableBiIdentityId =
			SCR_PlayerIdentityUtils.GetPlayerIdentityId(playerId);
		if (stableBiIdentityId.IsNull())
			return "";

		return NormalizeOpaquePlayerIdentityId(stableBiIdentityId);
	}

	protected bool IsLocalSessionIdentityId(string stableBiIdentityId)
	{
		return stableBiIdentityId.Length() >= 9
			&& stableBiIdentityId.Substring(0, 9) == "00bbbddd-";
	}

	protected int EnsureTestConnection(int playerId)
	{
		if (m_mTestConnectionGenerations.Contains(playerId))
		{
			int existingGeneration =
				m_mTestConnectionGenerations.Get(playerId);
			if (!BeginPlayerConnection(playerId, existingGeneration))
				return 0;

			return existingGeneration;
		}

		int generation = s_iNextTestConnectionGeneration;
		s_iNextTestConnectionGeneration++;
		m_mTestConnectionGenerations.Set(playerId, generation);
		m_mTestIdentityRevisions.Set(playerId, 0);
		m_mTestIdentityIds.Set(playerId, "");
		if (!BeginPlayerConnection(playerId, generation))
		{
			m_mTestConnectionGenerations.Remove(playerId);
			m_mTestIdentityRevisions.Remove(playerId);
			m_mTestIdentityIds.Remove(playerId);
			return 0;
		}

		return generation;
	}

	protected bool SynchronizeTestIdentity(int playerId)
	{
		int generation = EnsureTestConnection(playerId);
		if (generation <= 0)
			return false;

		string currentIdentityId = ResolveTestAuthorityIdentityId(playerId);
		if (currentIdentityId.IsEmpty())
			return false;

		string previousIdentityId = m_mTestIdentityIds.Get(playerId);
		int revision = m_mTestIdentityRevisions.Get(playerId);
		if (previousIdentityId == currentIdentityId && revision > 0)
		{
			return BindPlayerIdentity(
				playerId,
				generation,
				revision,
				currentIdentityId
			);
		}
		if (!previousIdentityId.IsEmpty()
			&& previousIdentityId != currentIdentityId
			&& (!IsLocalSessionIdentityId(previousIdentityId)
				|| IsLocalSessionIdentityId(currentIdentityId)))
		{
			return false;
		}

		revision++;
		bool synchronized;
		if (previousIdentityId.IsEmpty())
		{
			synchronized = BindPlayerIdentity(
				playerId,
				generation,
				revision,
				currentIdentityId
			);
		}
		else
		{
			synchronized = RebindPlayerIdentity(
				playerId,
				generation,
				revision,
				previousIdentityId,
				currentIdentityId
			);
		}

		if (!synchronized)
			return false;

		m_mTestIdentityIds.Set(playerId, currentIdentityId);
		m_mTestIdentityRevisions.Set(playerId, revision);
		return true;
	}

	protected bool OverwriteWithDifferentProfileForTesting(
		IEntity character,
		OPZO_PlayerIdentityState selectedState)
	{
		if (!selectedState)
			return false;

		ResourceName head;
		ResourceName body;
		if (selectedState.m_eGender == OPZO_BodyIdentityGender.MEN)
		{
			if (selectedState.m_rHead
				== "{24644218743CDFBD}Prefabs/Characters/Heads/Head_White_09.et")
			{
				head = "{04F4D8CBA36A534B}Prefabs/Characters/Heads/Head_Black_02.et";
				body = "{6253161EEAB88EAB}Prefabs/Characters/Basebody/CharacterBasebody_Black_02.et";
			}
			else
			{
				head = "{24644218743CDFBD}Prefabs/Characters/Heads/Head_White_09.et";
				body = "{0023F898C0FF18AA}Prefabs/Characters/Basebody/CharacterBasebody.et";
			}
		}
		else
		{
			if (selectedState.m_rHead
				== "{96A45241F33F5918}Prefabs/Characters/Heads/OPZO_Head_Natasha.et")
			{
				head = "{1974736D290D5879}Prefabs/Characters/Heads/OPZO_Head_Mara.et";
				body = "{D5129E711E7057B8}Prefabs/Characters/Basebody/OPZO_Basebody_Mara.et";
			}
			else
			{
				head = "{96A45241F33F5918}Prefabs/Characters/Heads/OPZO_Head_Natasha.et";
				body = "{2C6A624FB6425F25}Prefabs/Characters/Basebody/OPZO_Basebody_Natasha.et";
			}
		}

		SCR_CharacterIdentityComponent identityComponent =
			SCR_CharacterIdentityComponent.Cast(
				character.FindComponent(SCR_CharacterIdentityComponent)
			);
		if (!identityComponent)
			return false;

		Identity identity = identityComponent.GetIdentity();
		if (!identity)
			return false;

		VisualIdentity visualIdentity = identity.GetVisualIdentity();
		if (!visualIdentity)
			return false;

		visualIdentity.SetHead(head);
		visualIdentity.SetBody(body);
		identity.SetVisualIdentity(visualIdentity);
		identityComponent.SetIdentity(identity);
		identityComponent.CommitChanges();
		return true;
	}
}
