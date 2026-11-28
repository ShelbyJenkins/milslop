// Consumer-side validation for identity colors.
//
// This runs against a real OPZO_BodyIdentityComponent and the real
// MS_OPZOIdentityAdapterComponent inside a checked-in test world. Synthetic
// opaque identities and numeric playerIds stand in for SaltLine, while profile
// selection callbacks, idempotent assignment and the process-lifetime color
// generator remain production code.
//
// This covers the consumer wiring: a color is keyed by the opaque identity,
// survives a reconnect, is replaced by a reset, and is never returned to
// circulation.
//
// The validation world must contain exactly one production identity adapter
// and a catalog holding at least two applicable profiles. A missing alternative
// is a broken checked-in fixture and therefore fails instead of silently
// reducing integration coverage.

[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Test-only validation of identity color assignment, retention and reset")]
class MS_IdentityColorValidationComponentClass : SCR_BaseGameModeComponentClass
{
}

class MS_IdentityColorValidationComponent : SCR_BaseGameModeComponent
{
	protected static const int INITIALIZE_DELAY_MS = 500;
	protected static const int READINESS_RETRY_MS = 250;
	protected static const int MAX_READINESS_ATTEMPTS = 40;
	protected static const ResourceName CHARACTER_PREFAB =
		"{37578B1666981FCE}Prefabs/Characters/Core/Character_Base.et";
	protected static int s_iRunSerial;

	protected IEntity m_Owner;
	protected OPZO_BodyIdentityComponent m_OPZO;
	protected MS_OPZOIdentityAdapterComponent m_Adapter;
	protected IEntity m_QueuedResetEntity;
	protected string m_sIdentityAlpha;
	protected string m_sIdentityBravo;
	protected string m_sIdentityCharlie;
	protected bool m_bProfileEventObserved;
	protected bool m_bFinished;
	protected int m_iReadinessAttempts;
	protected int m_iProfileSelectedEvents;
	protected int m_iPassed;
	protected int m_iFailed;
	protected int m_iConnectionGeneration;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		if (!GetGame() || !Replication.IsServer())
			return;

		GetGame().GetCallqueue().CallLater(
			TryRunAll,
			INITIALIZE_DELAY_MS,
			false
		);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(TryRunAll);
		StopObservingProfileEvent();
		CleanupQueuedResetSubject();
		m_Adapter = null;
		m_OPZO = null;
		m_Owner = null;

		super.OnDelete(owner);
	}

	protected void TryRunAll()
	{
		if (m_bFinished || !m_Owner || m_Owner.IsDeleted())
			return;

		m_OPZO = OPZO_BodyIdentityComponent.GetInstance();
		m_Adapter = MS_OPZOIdentityAdapterComponent.Cast(
			m_Owner.FindComponent(MS_OPZOIdentityAdapterComponent)
		);
		if (!m_OPZO || !m_OPZO.IsReady() || !m_Adapter
			|| !m_Adapter.TestOnly_IsInitialized())
		{
			m_iReadinessAttempts++;
			if (m_iReadinessAttempts < MAX_READINESS_ATTEMPTS)
			{
				GetGame().GetCallqueue().CallLater(
					TryRunAll,
					READINESS_RETRY_MS,
					false
				);
				return;
			}

			m_bFinished = true;
			PrintFormat(
				"MS_IDENTITY_COLOR_VALIDATION result=fail reason=integration_not_ready attempts=%1 opzo=%2 adapter=%3",
				m_iReadinessAttempts,
				m_OPZO != null,
				m_Adapter != null,
				level: LogLevel.ERROR
			);
			return;
		}

		CreateRunIdentityIds();
		m_OPZO.GetOnIdentityProfileSelected().Insert(
			ObserveIdentityProfileSelected
		);
		m_bProfileEventObserved = true;

		CheckNewIdentityReceivesColor();
		CheckTwoIdentitiesDiffer();
		CheckReconnectRestoresColor();
		CheckReusedPlayerIdDoesNotRestoreColor();
		CheckDisconnectConsumesNoColor();
		CheckQueuedResetIssuesColorOnSpawnConsumption();
		StopObservingProfileEvent();
		m_bFinished = true;

		PrintFormat(
			"MS_IDENTITY_COLOR_VALIDATION result=%1 passed=%2 failed=%3 issued=%4 profileSelectedEvents=%5",
			FormatResult(),
			m_iPassed,
			m_iFailed,
			m_Adapter.TestOnly_GetIssuedColorCount(),
			m_iProfileSelectedEvents
		);
	}

	//------------------------------------------------------------------------
	// Cases
	//------------------------------------------------------------------------

	protected void CheckNewIdentityReceivesColor()
	{
		int playerId = 101;
		int issuedBefore = m_Adapter.TestOnly_GetIssuedColorCount();
		int eventsBefore = m_iProfileSelectedEvents;
		BindIdentity(playerId, m_sIdentityAlpha);

		int packedColor;
		Check(
			m_OPZO.TryGetProfileColor(m_sIdentityAlpha, packedColor),
			"new_identity_receives_color"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore + 1,
			"new_identity_emits_profile_selected_event"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore + 1,
			"production_adapter_issues_first_identity_color"
		);
	}

	protected void CheckTwoIdentitiesDiffer()
	{
		int issuedBefore = m_Adapter.TestOnly_GetIssuedColorCount();
		int eventsBefore = m_iProfileSelectedEvents;
		BindIdentity(202, m_sIdentityBravo);

		int alphaColor;
		int bravoColor;
		m_OPZO.TryGetProfileColor(m_sIdentityAlpha, alphaColor);
		m_OPZO.TryGetProfileColor(m_sIdentityBravo, bravoColor);
		Check(
			alphaColor != bravoColor,
			"two_identities_receive_different_colors"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore + 1,
			"second_identity_emits_profile_selected_event"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore + 1,
			"production_adapter_issues_second_identity_color"
		);
	}

	protected void CheckReconnectRestoresColor()
	{
		int originalColor;
		m_OPZO.TryGetProfileColor(m_sIdentityAlpha, originalColor);
		int issuedBefore = m_Adapter.TestOnly_GetIssuedColorCount();
		int eventsBefore = m_iProfileSelectedEvents;

		// Reconnect under a different numeric playerId. The opaque identity is
		// the key; the numeric id is a connection detail.
		UnbindIdentity(101);
		BindIdentity(303, m_sIdentityAlpha);

		int restoredColor;
		m_OPZO.TryGetProfileColor(m_sIdentityAlpha, restoredColor);
		Check(
			restoredColor == originalColor,
			"reconnect_under_new_player_id_restores_color"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore,
			"reconnect_consumes_no_color"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore,
			"reconnect_emits_no_profile_selected_event"
		);
	}

	protected void CheckReusedPlayerIdDoesNotRestoreColor()
	{
		int alphaColor;
		m_OPZO.TryGetProfileColor(m_sIdentityAlpha, alphaColor);
		int issuedBefore = m_Adapter.TestOnly_GetIssuedColorCount();
		int eventsBefore = m_iProfileSelectedEvents;

		// The numeric id 303 previously carried the alpha identity. Reusing it for
		// a different opaque identity must not inherit that color.
		UnbindIdentity(303);
		BindIdentity(303, m_sIdentityCharlie);

		int charlieColor;
		bool assigned =
			m_OPZO.TryGetProfileColor(m_sIdentityCharlie, charlieColor);
		Check(assigned, "reused_player_id_new_identity_receives_color");
		Check(
			charlieColor != alphaColor,
			"reused_player_id_does_not_inherit_previous_color"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore + 1,
			"reused_player_id_new_identity_emits_selection_event"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore + 1,
			"reused_player_id_consumes_exactly_one_color"
		);
	}

	protected void CheckDisconnectConsumesNoColor()
	{
		int issuedBefore = m_Adapter.TestOnly_GetIssuedColorCount();
		int eventsBefore = m_iProfileSelectedEvents;
		int bravoColor;
		m_OPZO.TryGetProfileColor(m_sIdentityBravo, bravoColor);

		UnbindIdentity(202);
		BindIdentity(404, m_sIdentityBravo);

		int afterColor;
		m_OPZO.TryGetProfileColor(m_sIdentityBravo, afterColor);
		Check(
			afterColor == bravoColor,
			"disconnect_reconnect_keeps_color"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore,
			"disconnect_reconnect_consumes_no_color"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore,
			"disconnect_reconnect_emits_no_selection_event"
		);
	}

	protected void CheckQueuedResetIssuesColorOnSpawnConsumption()
	{
		int previousColor;
		OPZO_PlayerIdentityState previousState =
			m_OPZO.GetIdentity(m_sIdentityBravo);
		if (!previousState
			|| !m_OPZO.TryGetProfileColor(m_sIdentityBravo, previousColor))
		{
			Check(false, "queued_reset_precondition_has_profile_and_color");
			return;
		}

		int issuedBefore = m_Adapter.TestOnly_GetIssuedColorCount();
		int eventsBefore = m_iProfileSelectedEvents;
		OPZO_IdentityResetResult result = m_OPZO.ResetIdentity(m_sIdentityBravo);
		if (result == OPZO_IdentityResetResult.NO_ALTERNATIVE)
		{
			Check(false, "fixture_catalog_has_queued_reset_alternative");
			return;
		}

		Check(
			result == OPZO_IdentityResetResult.QUEUED,
			"next_respawn_reset_is_queued"
		);
		int queuedColor;
		Check(
			m_OPZO.TryGetProfileColor(m_sIdentityBravo, queuedColor)
				&& queuedColor == previousColor,
			"queued_reset_preserves_color_before_spawn"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore,
			"queued_reset_consumes_no_color_before_spawn"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore,
			"queued_reset_emits_no_event_before_spawn"
		);
		if (result != OPZO_IdentityResetResult.QUEUED)
			return;

		OPZO_PlayerConnectionState connection =
			m_OPZO.GetPlayerConnectionState(404);
		if (!connection
			|| !m_OPZO.TestOnly_MarkQueuedResetDeathObserved(
				m_sIdentityBravo
			))
		{
			Check(false, "queued_reset_death_boundary_precondition");
			return;
		}

		OPZO_PlayerIdentityState outfit = m_OPZO.GetPlayerSpawnIdentity(404);
		m_QueuedResetEntity = SpawnQueuedResetEntity();
		if (!outfit || !m_QueuedResetEntity || !m_OPZO.ApplySpawnOutfit(404, m_QueuedResetEntity)
			|| !m_OPZO.BindPlayerEntity(
				404,
				connection.m_iConnectionGeneration,
				m_QueuedResetEntity,
				true
			))
		{
			Check(false, "queued_reset_spawn_consumption_succeeded");
			return;
		}

		OPZO_PlayerIdentityState replacement =
			m_OPZO.GetIdentity(m_sIdentityBravo);
		int replacementColor;
		bool assigned =
			m_OPZO.TryGetProfileColor(m_sIdentityBravo, replacementColor);
		Check(
			replacement && replacement.m_sProfileId == outfit.m_sProfileId && !replacement.m_bResetPending
				&& !replacement.m_bDeathObserved
				&& replacement.m_sProfileId != previousState.m_sProfileId,
			"queued_reset_consumes_into_alternative_profile"
		);
		Check(assigned, "queued_reset_event_assigns_replacement_color");
		Check(
			assigned && replacementColor != previousColor,
			"queued_reset_issues_different_color"
		);
		Check(
			m_iProfileSelectedEvents == eventsBefore + 1,
			"queued_reset_consumption_emits_profile_selected_event"
		);
		Check(
			m_Adapter.TestOnly_GetIssuedColorCount() == issuedBefore + 1,
			"queued_reset_consumption_uses_production_adapter_once"
		);
		Check(
			m_Adapter.TestOnly_HasIssuedColor(previousColor),
			"queued_reset_replaced_color_remains_burned"
		);
		CleanupQueuedResetSubject();
	}

	protected IEntity SpawnQueuedResetEntity()
	{
		Resource characterResource = Resource.Load(CHARACTER_PREFAB);
		if (!characterResource || !characterResource.IsValid()
			|| !m_Owner || !m_Owner.GetWorld())
		{
			return null;
		}

		vector transform[4];
		Math3D.MatrixIdentity4(transform);
		transform[3] = Vector(128, 1, 132);
		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.TransformMode = ETransformMode.WORLD;
		spawnParams.Transform = transform;
		return GetGame().SpawnEntityPrefabLocal(
			characterResource,
			m_Owner.GetWorld(),
			spawnParams
		);
	}

	protected void CleanupQueuedResetSubject()
	{
		if (m_OPZO)
		{
			OPZO_PlayerConnectionState connection =
				m_OPZO.GetPlayerConnectionState(404);
			if (connection)
			{
				m_OPZO.UnbindPlayerConnection(
					404,
					connection.m_iConnectionGeneration
				);
			}
		}

		if (m_QueuedResetEntity && !m_QueuedResetEntity.IsDeleted())
			SCR_EntityHelper.DeleteEntityAndChildren(m_QueuedResetEntity);
		m_QueuedResetEntity = null;
	}

	//------------------------------------------------------------------------
	// Harness
	//------------------------------------------------------------------------

	// Observer only. Assignment is intentionally left to the production adapter
	// whose event subscription is the subject of this fixture.
	protected void ObserveIdentityProfileSelected(string playerIdentityId)
	{
		m_iProfileSelectedEvents++;
	}

	protected void CreateRunIdentityIds()
	{
		s_iRunSerial++;
		string prefix = string.Format(
			"tw-identity-color-validation-%1-%2",
			System.GetUnixTime(),
			s_iRunSerial
		);
		m_sIdentityAlpha = prefix + "-alpha";
		m_sIdentityBravo = prefix + "-bravo";
		m_sIdentityCharlie = prefix + "-charlie";
	}

	protected void StopObservingProfileEvent()
	{
		if (!m_bProfileEventObserved || !m_OPZO)
			return;

		m_OPZO.GetOnIdentityProfileSelected().Remove(
			ObserveIdentityProfileSelected
		);
		m_bProfileEventObserved = false;
	}

	protected void BindIdentity(int playerId, string playerIdentityId)
	{
		m_iConnectionGeneration++;
		if (!m_OPZO.BeginPlayerConnection(playerId, m_iConnectionGeneration))
		{
			Check(false, "begin_player_connection_rejected");
			return;
		}

		if (!m_OPZO.BindPlayerIdentity(
			playerId,
			m_iConnectionGeneration,
			1,
			playerIdentityId
		))
		{
			Check(false, "bind_player_identity_rejected");
		}
	}

	protected void UnbindIdentity(int playerId)
	{
		OPZO_PlayerConnectionState connection =
			m_OPZO.GetPlayerConnectionState(playerId);
		if (!connection
			|| !m_OPZO.UnbindPlayerConnection(
				playerId,
				connection.m_iConnectionGeneration
			))
		{
			Check(false, "unbind_player_connection_rejected");
		}
	}

	protected void Check(bool condition, string caseName)
	{
		if (condition)
		{
			m_iPassed++;
			return;
		}

		m_iFailed++;
		PrintFormat(
			"MS_IDENTITY_COLOR_VALIDATION case=%1 result=failed",
			caseName,
			level: LogLevel.ERROR
		);
	}

	protected string FormatResult()
	{
		if (m_iFailed > 0)
			return "fail";

		return "pass";
	}
}
