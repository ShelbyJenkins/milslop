// Graphical loaded-world validation of RainbowVeil's assembled curtain-smoke
// contract. TastyWax owns generic static-color materialization coverage; this runner
// verifies that the production RV provider, arena configuration, smoke builder,
// and configured master PTC wire those pieces together correctly.

enum RV_ECurtainSmokeIntegrationState
{
	NONE,
	WAIT_FULL_BUILD,
	WAIT_LIVE_UNCHANGED,
	WAIT_LIVE_TRANSLATION,
	WAIT_LIVE_RESIZE,
	WAIT_LIVE_SHRINK,
	WAIT_INVALID_CLEAR,
	WAIT_RESTORED,
	WAIT_RUNTIME_CLEAR,
	WAIT_RUNTIME_RESTORE,
	WAIT_INITIAL_BUILD,
	WAIT_INITIAL_TRANSLATION,
	WAIT_REGULAR_ONLY,
	WAIT_RANGE_EXIT,
	WAIT_RANGE_RETURN,
	WAIT_PARTIAL_FAILURE,
	WAIT_SMOKE_DISABLED,
	WAIT_FINAL_FULL,
	WAIT_RAINBOW_MASTER_FAILURE,
	WAIT_RAINBOW_MASTER_RESTORE,
	FINISHED
}

[BaseContainerProps()]
class RV_CurtainSmokeIntegrationPlasmaConfiguration : RV_CurtainPlasmaConfiguration
{
	void SetMasterParticleEffectForValidation(ResourceName masterParticleEffect)
	{
		m_rMasterParticleEffect = masterParticleEffect;
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Graphical integration runner for assembled RainbowVeil curtain smoke")]
class RV_CurtainSmokeIntegrationValidationComponentClass :
	SCR_BaseGameModeComponentClass
{
}

// Requests travel through the owning player controller; the game mode belongs
// to the server. This hook is inert outside the authored validation world.
modded class SCR_PlayerController
{
	void RV_RequestSmokeValidation(string zoneId, bool available = true)
	{
		Rpc(RpcAsk_RVSmokeValidation, zoneId, available);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_RVSmokeValidation(string zoneId, bool available)
	{
		SCR_BaseGameMode mode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		if (!mode) return;
		RV_CurtainSmokeIntegrationValidationComponent validation = RV_CurtainSmokeIntegrationValidationComponent.Cast(mode.FindComponent(RV_CurtainSmokeIntegrationValidationComponent));
		if (validation) validation.ApplyValidationRequest(zoneId, available);
	}
}

class RV_CurtainSmokeIntegrationValidationComponent :
	SCR_BaseGameModeComponent
{
	protected static const int BEGIN_DELAY_MS = 100;
	protected static const int HEADLESS_SETTLE_DELAY_MS = 500;
	protected static const int POLL_INTERVAL_MS = 100;
	protected static const int MAX_STATE_POLLS = 200;
	protected int m_iPlayerWaits;
	protected static const float FLOAT_TOLERANCE = 0.001;
	protected static const float POSITION_TOLERANCE = 0.05;
	protected static const int FULL_POINT_COUNT = 12;
	protected static const int INITIAL_POINT_COUNT = 8;
	protected static const int FULL_BATCH_SIZE = 4;
	protected static const int CLEAR_RESTORE_CYCLES = 3;
	protected static const string FULL_ZONE_ID = "rv_smoke_full_live";
	protected static const string INITIAL_ZONE_ID = "rv_smoke_initial";
	protected static const string REGULAR_ONLY_ZONE_ID =
		"rv_smoke_regular_only";
	protected static const string PARTIAL_FAILURE_ZONE_ID =
		"rv_smoke_partial_failure";
	protected static const string DISABLED_ZONE_ID = "rv_smoke_disabled";
	protected static const ResourceName MASTER_PTC =
		"{D9B4A1E62C73F850}Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc";
	protected static const ResourceName SKY_PTC =
		"{71B58A1DA15B3536}Particles/RainbowVeil/RV_CurtainSmoke_Sky.ptc";
	protected static const ResourceName GROUND_PTC =
		"{ECD7717C7319CD27}Particles/RainbowVeil/RV_CurtainSmoke_Ground.ptc";
	protected static const ResourceName OUTER_WALL_PTC =
		"{05CE77FA1D78C926}Particles/RainbowVeil/RV_CurtainSmoke_OuterWall.ptc";
	protected static const ResourceName INNER_WALL_PTC =
		"{370D44D2B1164C36}Particles/RainbowVeil/RV_CurtainSmoke_InnerWall.ptc";

	[Attribute("1", UIWidgets.CheckBox, "Run once when this graphical test game mode starts.", category: "RainbowVeil Test/Curtain Smoke")]
	protected bool m_bRunOnStart;

	protected IEntity m_Owner;
	protected RV_PlayZoneComponent m_Provider;
	protected RV_PlayZoneSelectionComponent m_Selection;
	protected RV_CurtainSmokeComponent m_Smoke;
	protected CameraBase m_PreviousCamera;
	protected SCR_CameraBase m_RangeCamera;
	protected int m_iBuildsBeforeRangeExit;
	protected RV_ECurtainSmokeIntegrationState m_eState;
	protected int m_iStatePolls;
	protected int m_iPassed;
	protected int m_iFailed;
	protected bool m_bStarted;
	protected bool m_bFinished;
	protected int m_iProviderSerialBefore;
	protected int m_iGeometryChecksBefore;
	protected int m_iReconciliationsBefore;
	protected int m_iExpectedResizedPointCount;
	protected int m_iClearRestoreCycle;
	protected vector m_vLiveTranslation;
	protected ref RV_ZonePolygon m_FinalLiveShape;
	protected ref array<vector> m_aLiveBaseVertices = {};
	protected ref array<IEntity> m_aCapturedEntities = {};
	protected ref array<vector> m_aCapturedPositions = {};
	protected ref array<int> m_aCapturedRed = {};
	protected ref array<int> m_aCapturedGreen = {};
	protected ref array<int> m_aCapturedBlue = {};
	protected ref array<IEntity> m_aCapturedRegularRoots = {};
	protected ref array<IEntity> m_aCapturedStaticEntities = {};
	protected ref array<IEntity> m_aCapturedParticleEffects = {};

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		if (!m_bRunOnStart || m_bStarted)
			return;

		m_bStarted = true;
		if (!GetGame())
		{
			Fail("bootstrap", "game_unavailable");
			return;
		}
		if (System.IsConsoleApp())
		{
			GetGame().GetCallqueue().CallLater(
				BeginHeadlessValidation,
				BEGIN_DELAY_MS,
				false
			);
			return;
		}
		GetGame().GetCallqueue().CallLater(
			BeginValidation,
			BEGIN_DELAY_MS,
			false
		);
	}

	override void OnGameModeEnd(SCR_GameModeEndData data)
	{
		CleanUpValidation();
		m_Provider = null;
		m_Selection = null;
		m_Smoke = null;
		m_Owner = null;
		super.OnGameModeEnd(data);
	}

	protected void BeginValidation()
	{
		if (m_bFinished || !m_Owner || m_Owner.IsDeleted())
			return;
		if (!GetGame().GetPlayerController())
		{
			m_iPlayerWaits++;
			if (m_iPlayerWaits > MAX_STATE_POLLS)
				Fail("bootstrap", "local_player_controller_timeout");
			else
				GetGame().GetCallqueue().CallLater(BeginValidation, POLL_INTERVAL_MS, false);
			return;
		}

		if (!ResolveProductionComponents())
			return;
		if (!Require(
			SelectValidationZone(FULL_ZONE_ID),
			"bootstrap",
			"full_live_selection_failed"
		))
			return;

		Print(
			"RV_CURTAIN_SMOKE_IT event=started scope=assembled_runtime"
		);
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_FULL_BUILD);
		SchedulePoll();
	}

	protected bool ResolveProductionComponents()
	{
		m_Provider = RV_PlayZoneComponent.Cast(
			m_Owner.FindComponent(RV_PlayZoneComponent)
		);
		m_Selection = RV_PlayZoneSelectionComponent.Cast(
			m_Owner.FindComponent(RV_PlayZoneSelectionComponent)
		);
		m_Smoke = RV_CurtainSmokeComponent.Cast(
			m_Owner.FindComponent(RV_CurtainSmokeComponent)
		);
		if (!Require(
			m_Provider && m_Selection && m_Smoke,
			"bootstrap",
			"production_components_missing"
		))
			return false;
		return true;
	}

	protected bool SelectValidationZone(string zoneId)
	{
		if (!Replication.IsClient()) return m_Selection.SelectZoneById(zoneId);
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!player) return false;
		player.RV_RequestSmokeValidation(zoneId);
		return true;
	}

	protected bool SetValidationRuntimeAvailable(bool available)
	{
		if (!Replication.IsClient()) return m_Provider.SetRuntimeAvailable(available);
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!player) return false;
		player.RV_RequestSmokeValidation("", available);
		return true;
	}

	void ApplyValidationRequest(string zoneId, bool available)
	{
		if (!m_bRunOnStart || !Replication.IsServer() || !m_Selection) return;
		if (zoneId.IsEmpty())
		{
			if (!m_Provider.SetRuntimeAvailable(available))
				Print("RV_CURTAIN_SMOKE_IT event=case_fail state=runtime reason=authority_rejected_availability", LogLevel.ERROR);
			return;
		}
		if (zoneId != FULL_ZONE_ID && zoneId != INITIAL_ZONE_ID && zoneId != REGULAR_ONLY_ZONE_ID
			&& zoneId != PARTIAL_FAILURE_ZONE_ID && zoneId != DISABLED_ZONE_ID) return;
		if (!m_Selection.SelectZoneById(zoneId))
			Print("RV_CURTAIN_SMOKE_IT event=case_fail state=selection reason=authority_rejected_zone", LogLevel.ERROR);
	}

	protected void BeginHeadlessValidation()
	{
		if (m_bFinished || !m_Owner || m_Owner.IsDeleted())
			return;
		if (!ResolveProductionComponents())
			return;
		if (!Require(
			m_Selection.SelectZoneById(FULL_ZONE_ID),
			"headless_suppression",
			"full_live_selection_failed"
		))
			return;

		Print(
			"RV_CURTAIN_SMOKE_IT event=started scope=headless_suppression"
		);
		GetGame().GetCallqueue().CallLater(
			CompleteHeadlessValidation,
			HEADLESS_SETTLE_DELAY_MS,
			false
		);
	}

	protected void CompleteHeadlessValidation()
	{
		if (m_bFinished)
			return;
		if (!Require(
			System.IsConsoleApp()
				&& m_Provider.IsReady()
				&& m_Provider.GetActiveZoneId() == FULL_ZONE_ID
				&& !m_Smoke.IsSmokeInitialized()
				&& m_Smoke.GetActiveOccurrenceCount() == 0
				&& m_Smoke.GetActiveParticleChildCount() == 0
				&& !m_Smoke.IsBuildPending()
				&& !m_Smoke.IsRainbowGeometryCheckScheduled()
				&& !m_Smoke.EnsureRainbowMasterReady(),
			"headless_suppression",
			"presentation_runtime_was_not_fully_suppressed"
		))
			return;
		RecordCasePass("headless_presentation_is_suppressed");
		Finish();
	}

	protected void PollState()
	{
		if (m_bFinished)
			return;

		m_iStatePolls++;
		if (m_iStatePolls > MAX_STATE_POLLS)
		{
			Fail(GetStateName(), "state_timeout");
			return;
		}

		switch (m_eState)
		{
			case RV_ECurtainSmokeIntegrationState.WAIT_FULL_BUILD:
				PollFullBuild();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_UNCHANGED:
				PollLiveUnchanged();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_TRANSLATION:
				PollLiveTranslation();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_RESIZE:
				PollLiveResize();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_SHRINK:
				PollLiveShrink();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_INVALID_CLEAR:
				PollInvalidClear();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_RESTORED:
				PollRestored();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_RUNTIME_CLEAR:
				PollRuntimeClear();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_RUNTIME_RESTORE:
				PollRuntimeRestore();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_INITIAL_BUILD:
				PollInitialBuild();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_INITIAL_TRANSLATION:
				PollInitialTranslation();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_REGULAR_ONLY:
				PollRegularOnly();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_RANGE_EXIT:
			case RV_ECurtainSmokeIntegrationState.WAIT_RANGE_RETURN:
				PollCameraRange();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_PARTIAL_FAILURE:
				PollPartialFailure();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_SMOKE_DISABLED:
				PollSmokeDisabled();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_FINAL_FULL:
				PollFinalFull();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_RAINBOW_MASTER_FAILURE:
				PollRainbowMasterFailure();
				break;
			case RV_ECurtainSmokeIntegrationState.WAIT_RAINBOW_MASTER_RESTORE:
				PollRainbowMasterRestore();
				break;
		}

		SchedulePoll();
	}

	protected void PollFullBuild()
	{
		if (!IsSettled(FULL_ZONE_ID, FULL_POINT_COUNT, true)
			|| !HaveMaterializedRainbow(FULL_POINT_COUNT))
		{
			return;
		}
		if (!ValidateFullAssembly("initial_full_build", FULL_POINT_COUNT))
			return;
		if (!Require(
			m_Smoke.GetRainbowReconciliationCount() == 0,
			"initial_full_build",
			"live_timer_overtook_initial_batches"
		))
			return;
		RecordCasePass("initial_construction_and_materialization");

		RV_ZonePolygon current = RV_ZonePolygon.Cast(
			m_Provider.GetZoneShape()
		);
		if (!Require(
			current != null,
			"live_unchanged",
			"selected_shape_is_not_polygon"
		))
			return;
		m_aLiveBaseVertices = current.GetVertices();
		CaptureRainbow();
		m_iProviderSerialBefore = m_Provider.GetSnapshotSerial();
		m_iGeometryChecksBefore = m_Smoke.GetRainbowGeometryCheckCount();
		m_iReconciliationsBefore =
			m_Smoke.GetRainbowReconciliationCount();
		m_Provider.SetZoneShape(BuildLiveShape(1.0, vector.Zero));
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_LIVE_UNCHANGED);
	}

	protected void PollLiveUnchanged()
	{
		if (m_Provider.GetSnapshotSerial() <= m_iProviderSerialBefore
			|| !IsSettled(FULL_ZONE_ID, FULL_POINT_COUNT, true)
			|| m_Smoke.GetRainbowGeometryCheckCount()
				<= m_iGeometryChecksBefore)
		{
			return;
		}
		if (!Require(
			m_Smoke.GetRainbowReconciliationCount()
				== m_iReconciliationsBefore
				&& MatchesCapturedRainbow(true, true),
			"live_unchanged",
			"serial_only_revision_rebuilt_rainbow"
		))
			return;
		RecordCasePass("live_serial_only_revision_is_idempotent");

		m_vLiveTranslation = Vector(4, 0, 3);
		m_iProviderSerialBefore = m_Provider.GetSnapshotSerial();
		m_iGeometryChecksBefore = m_Smoke.GetRainbowGeometryCheckCount();
		m_iReconciliationsBefore =
			m_Smoke.GetRainbowReconciliationCount();
		m_Provider.SetZoneShape(BuildLiveShape(1.0, m_vLiveTranslation));
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_LIVE_TRANSLATION);
	}

	protected void PollLiveTranslation()
	{
		if (m_Provider.GetSnapshotSerial() <= m_iProviderSerialBefore
			|| !IsSettled(FULL_ZONE_ID, FULL_POINT_COUNT, true)
			|| m_Smoke.GetRainbowReconciliationCount()
				<= m_iReconciliationsBefore)
		{
			return;
		}
		if (!Require(
			MatchesCapturedTranslation(m_vLiveTranslation)
				&& m_Smoke.GetRainbowGeometryCheckCount()
					== m_iGeometryChecksBefore + 1
				&& m_Smoke.GetLastReconciliationMovedCount()
					== FULL_POINT_COUNT
				&& m_Smoke.GetLastReconciliationRecoloredCount() == 0
				&& m_Smoke.GetLastReconciliationAddedCount() == 0
				&& m_Smoke.GetLastReconciliationRemovedCount() == 0,
			"live_translation",
			"translated_geometry_was_not_reused_and_moved_once"
		))
			return;
		RecordCasePass("live_translation_reuses_occurrences");

		CaptureRainbow();
		m_iProviderSerialBefore = m_Provider.GetSnapshotSerial();
		m_iGeometryChecksBefore = m_Smoke.GetRainbowGeometryCheckCount();
		m_iReconciliationsBefore =
			m_Smoke.GetRainbowReconciliationCount();
		m_Provider.SetZoneShape(BuildLiveShape(1.1, m_vLiveTranslation));
		m_Provider.SetZoneShape(BuildLiveShape(1.25, m_vLiveTranslation));
		m_FinalLiveShape = BuildLiveShape(1.5, m_vLiveTranslation);
		m_iExpectedResizedPointCount = ExpectedRainbowPointCount(
			m_FinalLiveShape,
			8,
			64
		);
		m_Provider.SetZoneShape(m_FinalLiveShape);
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_LIVE_RESIZE);
	}

	protected void PollLiveResize()
	{
		if (m_Provider.GetSnapshotSerial() <= m_iProviderSerialBefore
			|| !IsSettled(
				FULL_ZONE_ID,
				m_iExpectedResizedPointCount,
				true
			)
			|| m_Smoke.GetRainbowReconciliationCount()
				<= m_iReconciliationsBefore)
		{
			return;
		}
		if (!Require(
			m_iExpectedResizedPointCount > FULL_POINT_COUNT
				&& SharedCapturedIdentitiesRemain()
				&& m_Smoke.GetRainbowGeometryCheckCount()
					== m_iGeometryChecksBefore + 1
				&& m_Smoke.GetRainbowReconciliationCount()
					== m_iReconciliationsBefore + 1
				&& m_Smoke.GetLastReconciliationAddedCount()
					== m_iExpectedResizedPointCount - FULL_POINT_COUNT
				&& m_Smoke.GetLastReconciliationRemovedCount() == 0
				&& m_Smoke.GetLastReconciliationRecoloredCount() > 0
				&& ValidateRainbowColors(m_iExpectedResizedPointCount),
			"live_resize",
			"rapid_resize_did_not_coalesce_and_reconcile"
		))
			return;
		RecordCasePass("live_resize_coalesces_adds_and_recolors");

		CaptureRainbow();
		m_iProviderSerialBefore = m_Provider.GetSnapshotSerial();
		m_iGeometryChecksBefore = m_Smoke.GetRainbowGeometryCheckCount();
		m_iReconciliationsBefore =
			m_Smoke.GetRainbowReconciliationCount();
		m_FinalLiveShape = BuildLiveShape(0.5, m_vLiveTranslation);
		m_iExpectedResizedPointCount = ExpectedRainbowPointCount(
			m_FinalLiveShape,
			8,
			64
		);
		m_Provider.SetZoneShape(m_FinalLiveShape);
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_LIVE_SHRINK);
	}

	protected void PollLiveShrink()
	{
		if (m_Provider.GetSnapshotSerial() <= m_iProviderSerialBefore
			|| !IsSettled(
				FULL_ZONE_ID,
				m_iExpectedResizedPointCount,
				true
			)
			|| m_Smoke.GetRainbowReconciliationCount()
				<= m_iReconciliationsBefore)
		{
			return;
		}
		int previousPointCount = m_aCapturedEntities.Count();
		if (!Require(
			m_iExpectedResizedPointCount < previousPointCount
				&& ShrunkRainbowReusesPrefixAndDeletesTail(
					m_iExpectedResizedPointCount
				)
				&& m_Smoke.GetRainbowGeometryCheckCount()
					== m_iGeometryChecksBefore + 1
				&& m_Smoke.GetRainbowReconciliationCount()
					== m_iReconciliationsBefore + 1
				&& m_Smoke.GetLastReconciliationMovedCount()
					== m_iExpectedResizedPointCount
				&& m_Smoke.GetLastReconciliationAddedCount() == 0
				&& m_Smoke.GetLastReconciliationRemovedCount()
					== previousPointCount - m_iExpectedResizedPointCount
				&& m_Smoke.GetLastReconciliationRecoloredCount() > 0
				&& ValidateRainbowColors(m_iExpectedResizedPointCount),
			"live_shrink",
			"shrink_did_not_reuse_prefix_and_delete_removed_occurrences"
		))
			return;
		RecordCasePass("live_shrink_removes_stale_occurrences");

		CaptureRuntimeEntities();
		RV_ZoneCircle invalidShape = new RV_ZoneCircle();
		m_Provider.SetZoneShape(invalidShape);
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_INVALID_CLEAR);
	}

	protected void PollInvalidClear()
	{
		if (m_Provider.GetStatus() != RV_EPlayZoneStatus.MISCONFIGURED
			|| m_Smoke.GetActiveOccurrenceCount() != 0
			|| m_Smoke.IsBuildPending())
		{
			return;
		}
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& !m_Smoke.IsRainbowGeometryCheckScheduled(),
			"invalid_geometry",
			"invalid_snapshot_did_not_fail_closed"
		))
			return;
		RecordCasePass("invalid_geometry_clears_fail_closed");

		m_Provider.SetZoneShape(m_FinalLiveShape);
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_RESTORED);
	}

	protected void PollRestored()
	{
		if (!IsSettled(
			FULL_ZONE_ID,
			m_iExpectedResizedPointCount,
			true
		) || !HaveMaterializedRainbow(m_iExpectedResizedPointCount))
		{
			return;
		}
		if (!Require(
			m_Smoke.GetRootSpawnFailureCount() == 0
				&& ValidateRainbowColors(m_iExpectedResizedPointCount),
			"restored_geometry",
			"restored_snapshot_did_not_rebuild"
		))
			return;
		RecordCasePass("restored_geometry_rebuilds");
		m_iClearRestoreCycle = 0;
		BeginRuntimeClearCycle();
	}

	protected void BeginRuntimeClearCycle()
	{
		CaptureRuntimeEntities();
		if (!Require(
			SetValidationRuntimeAvailable(false),
			"runtime_clear",
			"provider_clear_rejected"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_RUNTIME_CLEAR);
	}

	protected void PollRuntimeClear()
	{
		if (m_Provider.GetStatus() != RV_EPlayZoneStatus.CLEARED
			|| m_Smoke.GetActiveOccurrenceCount() != 0
			|| m_Smoke.IsBuildPending())
		{
			return;
		}
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& !m_Smoke.IsRainbowGeometryCheckScheduled(),
			"runtime_clear",
			"provider_clear_left_smoke_or_callbacks"
		))
			return;
		if (!Require(
			SetValidationRuntimeAvailable(true),
			"runtime_restore",
			"provider_restore_rejected"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_RUNTIME_RESTORE);
	}

	protected void PollRuntimeRestore()
	{
		if (!IsSettled(
			FULL_ZONE_ID,
			m_iExpectedResizedPointCount,
			true
		))
		{
			return;
		}
		if (!Require(
			m_Smoke.GetRootSpawnFailureCount() == 0
				&& ValidateRainbowColors(m_iExpectedResizedPointCount),
			"runtime_restore",
			"provider_restore_rebuilt_invalid_state"
		))
			return;

		m_iClearRestoreCycle++;
		if (m_iClearRestoreCycle < CLEAR_RESTORE_CYCLES)
		{
			BeginRuntimeClearCycle();
			return;
		}
		RecordCasePass("repeated_clear_restore_has_no_leaks");

		CaptureRuntimeEntities();
		if (!Require(
			SelectValidationZone(INITIAL_ZONE_ID),
			"initial_only",
			"initial_zone_selection_failed"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_INITIAL_BUILD);
	}

	protected void PollInitialBuild()
	{
		if (!IsSettled(INITIAL_ZONE_ID, INITIAL_POINT_COUNT, true)
			|| !HaveMaterializedRainbow(INITIAL_POINT_COUNT))
		{
			return;
		}
		RV_CurtainSmokeConfiguration configuration =
			m_Smoke.GetResolvedSmokeConfiguration();
		RV_CurtainPlasmaConfiguration rainbow;
		if (configuration)
			rainbow = configuration.GetPlasma();
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& rainbow
				&& rainbow.GetUpdateMode()
					== RV_ECurtainRainbowUpdateMode.INITIAL_ONLY
				&& IsNear(rainbow.GetSpacing(), 12)
				&& IsNear(rainbow.GetSaturation(), 0.5)
				&& IsNear(rainbow.GetValue(), 0.75)
				&& ValidateRainbowColors(INITIAL_POINT_COUNT),
			"initial_only",
			"arena_switch_kept_stale_rainbow_or_configuration"
		))
			return;
		RecordCasePass("arena_switch_reloads_initial_only_configuration");

		RV_ZonePolygon current = RV_ZonePolygon.Cast(
			m_Provider.GetZoneShape()
		);
		if (!Require(
			current != null,
			"initial_only",
			"initial_shape_is_not_polygon"
		))
			return;
		ref array<vector> vertices = current.GetVertices();
		CaptureRainbow();
		m_aCapturedRegularRoots.Clear();
		m_Smoke.GetRegularOccurrenceRoots(m_aCapturedRegularRoots);
		m_iProviderSerialBefore = m_Provider.GetSnapshotSerial();
		m_iGeometryChecksBefore = m_Smoke.GetRainbowGeometryCheckCount();
		RV_ZonePolygon translated = BuildShape(
			vertices,
			1.0,
			Vector(7, 0, -5)
		);
		m_Provider.SetZoneShape(translated);
		SetState(
			RV_ECurtainSmokeIntegrationState.WAIT_INITIAL_TRANSLATION
		);
	}

	protected void PollInitialTranslation()
	{
		if (m_Provider.GetSnapshotSerial() <= m_iProviderSerialBefore
			|| !IsSettled(INITIAL_ZONE_ID, INITIAL_POINT_COUNT, true))
		{
			return;
		}
		if (!Require(
			MatchesCapturedRainbow(true, true)
				&& CapturedRegularRootsAreDeleted()
				&& m_Smoke.GetRainbowGeometryCheckCount()
					== m_iGeometryChecksBefore,
			"initial_only",
			"initial_only_did_not_preserve_rainbow_and_rebuild_regular_roots"
		))
			return;
		RecordCasePass("initial_only_retains_identity_position_and_color");

		CaptureRuntimeEntities();
		m_PreviousCamera = GetGame().GetCameraManager().CurrentCamera();
		m_RangeCamera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, m_Owner.GetWorld()));
		if (!Require(m_RangeCamera && GetGame().GetCameraManager().SetCamera(m_RangeCamera), "camera_range", "camera_unavailable"))
			return;
		m_RangeCamera.SetOrigin(m_Owner.GetOrigin());
		m_RangeCamera.Update();
		if (!Require(
			SelectValidationZone(REGULAR_ONLY_ZONE_ID),
			"regular_only",
			"regular_only_selection_failed"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_REGULAR_ONLY);
	}

	protected void PollRegularOnly()
	{
		if (!IsSettled(REGULAR_ONLY_ZONE_ID, 0, true)
			|| !HaveMaterializedStaticRainbow(12))
			return;
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& !m_Smoke.IsRainbowEnabled()
				&& m_Smoke.GetRainbowOccurrenceCount() == 0
				&& m_Smoke.IsStaticRainbowEnabled()
				&& m_Smoke.GetStaticRainbowOccurrenceCount() == 12
				&& m_Smoke.GetRegularOccurrenceRootCount() > 0
				&& ValidateRegularGroups(false, false),
			"regular_only",
			"static_rgb_or_regular_smoke_missing_when_plasma_disabled"
		))
			return;
		RecordCasePass("static_rgb_and_regular_smoke_run_without_plasma");

		CaptureRuntimeEntities();
		m_iBuildsBeforeRangeExit = m_Smoke.GetBuildCount();
		m_iProviderSerialBefore = m_Provider.GetSnapshotSerial();
		m_RangeCamera.SetOrigin(m_Owner.GetOrigin() + vector.Up * 200);
		m_RangeCamera.Update();
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_RANGE_EXIT);
	}

	protected void PollCameraRange()
	{
		if (m_Smoke.IsBuildPending())
			return;
		if (m_eState == RV_ECurtainSmokeIntegrationState.WAIT_RANGE_EXIT)
		{
			if (m_Smoke.GetActiveOccurrenceCount() || !CapturedEntitiesAreDeleted())
				return;
			m_RangeCamera.SetOrigin(m_Owner.GetOrigin());
			m_RangeCamera.Update();
			SetState(RV_ECurtainSmokeIntegrationState.WAIT_RANGE_RETURN);
			return;
		}
		if (!IsSettled(REGULAR_ONLY_ZONE_ID, 0, true) || !HaveMaterializedStaticRainbow(12))
			return;
		if (!Require(m_Provider.GetSnapshotSerial() == m_iProviderSerialBefore && m_Smoke.GetBuildCount() == m_iBuildsBeforeRangeExit,
			"camera_range", "camera_rebuilt_wall"))
			return;
		RecordCasePass("camera_range_deletes_and_restores_local_smoke");
		CaptureRuntimeEntities();
		if (!Require(
			SelectValidationZone(PARTIAL_FAILURE_ZONE_ID),
			"partial_failure",
			"partial_failure_selection_failed"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_PARTIAL_FAILURE);
	}

	protected void PollPartialFailure()
	{
		if (!IsSettled(PARTIAL_FAILURE_ZONE_ID, FULL_POINT_COUNT, true)
			|| !HaveMaterializedRainbow(FULL_POINT_COUNT))
		{
			return;
		}
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& m_Smoke.GetRootSpawnFailureCount() == 0
				&& ValidateRegularGroups(true, true)
				&& ValidateRainbowColors(FULL_POINT_COUNT),
			"partial_failure",
			"one_invalid_regular_group_suppressed_siblings_or_rainbow"
		))
			return;
		RecordCasePass("regular_group_failure_is_isolated");

		CaptureRuntimeEntities();
		if (!Require(
			SelectValidationZone(DISABLED_ZONE_ID),
			"smoke_disabled",
			"disabled_zone_selection_failed"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_SMOKE_DISABLED);
	}

	protected void PollSmokeDisabled()
	{
		if (!IsSettled(DISABLED_ZONE_ID, FULL_POINT_COUNT, false)
			|| !HaveMaterializedRainbow(FULL_POINT_COUNT))
		{
			return;
		}
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& !m_Smoke.IsSmokeEnabled()
				&& m_Smoke.IsRainbowEnabled()
				&& m_Smoke.GetStaticRainbowOccurrenceCount() == 0
				&& m_Smoke.GetActiveParticleChildCount() == FULL_POINT_COUNT
				&& ValidateRainbowColors(FULL_POINT_COUNT),
			"smoke_disabled",
			"smoke_disable_suppressed_plasma_or_left_smoke"
		))
			return;
		RecordCasePass("plasma_runs_with_smoke_disabled");

		if (!Require(
			SelectValidationZone(FULL_ZONE_ID),
			"final_full",
			"final_full_selection_failed"
		))
			return;
		SetState(RV_ECurtainSmokeIntegrationState.WAIT_FINAL_FULL);
	}

	protected void PollFinalFull()
	{
		if (!IsSettled(FULL_ZONE_ID, FULL_POINT_COUNT, true)
			|| !HaveMaterializedRainbow(FULL_POINT_COUNT))
		{
			return;
		}
		if (!ValidateFullAssembly("final_full", FULL_POINT_COUNT))
			return;
		RecordCasePass("reenable_and_config_reload_are_clean");

		CaptureRuntimeEntities();
		if (!SetMasterParticleEffectForValidation(""))
			return;
		m_Smoke.RequestRebuild();
		SetState(
			RV_ECurtainSmokeIntegrationState.WAIT_RAINBOW_MASTER_FAILURE
		);
	}

	protected void PollRainbowMasterFailure()
	{
		if (!m_Provider.IsReady()
			|| m_Provider.GetActiveZoneId() != FULL_ZONE_ID
			|| !m_Smoke.IsSmokeInitialized()
			|| m_Smoke.IsBuildPending()
			|| m_Smoke.GetRegularOccurrenceRootCount() <= 0)
		{
			return;
		}
		if (!Require(
			CapturedEntitiesAreDeleted()
				&& !m_Smoke.EnsureRainbowMasterReady()
				&& m_Smoke.IsRainbowEnabled()
				&& m_Smoke.GetRainbowOccurrenceCount() == 0
				&& m_Smoke.GetActiveOccurrenceCount()
					== m_Smoke.GetRegularOccurrenceRootCount()
				&& m_Smoke.GetRootSpawnFailureCount() == 0
				&& !m_Smoke.IsRainbowGeometryCheckScheduled()
				&& ValidateRegularGroups(false, true),
			"rainbow_master_failure",
			"missing_rainbow_master_suppressed_or_staled_regular_smoke"
		))
			return;
		RecordCasePass("rainbow_master_failure_is_isolated");

		CaptureRuntimeEntities();
		if (!SetMasterParticleEffectForValidation(MASTER_PTC))
			return;
		m_Smoke.RequestRebuild();
		SetState(
			RV_ECurtainSmokeIntegrationState.WAIT_RAINBOW_MASTER_RESTORE
		);
	}

	protected bool SetMasterParticleEffectForValidation(ResourceName master)
	{
		RV_CurtainSmokeIntegrationPlasmaConfiguration rainbow =
			RV_CurtainSmokeIntegrationPlasmaConfiguration.Cast(
				m_Smoke.GetResolvedSmokeConfiguration().GetPlasma());
		if (!Require(rainbow != null, "master_authoring", "mutable_configuration_missing"))
			return false;
		rainbow.SetMasterParticleEffectForValidation(master);
		return true;
	}

	protected void PollRainbowMasterRestore()
	{
		if (!IsSettled(FULL_ZONE_ID, FULL_POINT_COUNT, true)
			|| !HaveMaterializedRainbow(FULL_POINT_COUNT))
		{
			return;
		}
		if (!Require(
			CapturedEntitiesAreDeleted(),
			"rainbow_master_restore",
			"master_restore_left_failure_state_regular_roots"
		))
			return;
		if (!ValidateFullAssembly(
			"rainbow_master_restore",
			FULL_POINT_COUNT
		))
			return;
		RecordCasePass("rainbow_master_restore_rebuilds_cleanly");
		Finish();
	}

	protected bool ValidateFullAssembly(string scope, int expectedPointCount)
	{
		RV_CurtainSmokeConfiguration configuration =
			m_Smoke.GetResolvedSmokeConfiguration();
		RV_CurtainPlasmaConfiguration rainbow;
		if (configuration)
			rainbow = configuration.GetPlasma();
		if (!Require(
			m_Provider.IsReady()
				&& m_Provider.GetActiveZoneId() == FULL_ZONE_ID
				&& m_Smoke.IsSmokeInitialized()
				&& m_Smoke.IsEnvironmentEnabled()
				&& m_Smoke.IsSmokeEnabled()
				&& m_Smoke.IsRainbowEnabled()
				&& m_Smoke.GetLastProviderZoneId() == FULL_ZONE_ID
				&& m_Smoke.GetLastProviderSnapshotSerial()
					== m_Provider.GetSnapshotSerial(),
			scope,
			"provider_and_smoke_snapshot_not_coherent"
		))
			return false;
		if (!Require(
			configuration && rainbow
				&& configuration.GetMaximumOccurrences() == 64
				&& configuration.GetOccurrenceSpawnBatchSize()
					== FULL_BATCH_SIZE
				&& IsNear(rainbow.GetSpacing(), 8)
				&& IsNear(rainbow.GetSaturation(), 1)
				&& IsNear(rainbow.GetValue(), 1)
				&& rainbow.GetUpdateMode()
					== RV_ECurtainRainbowUpdateMode.LIVE_WHEN_GEOMETRY_CHANGES
				&& IsNear(rainbow.GetUpdateIntervalSeconds(), 0.1),
			scope,
			"resolved_full_configuration_mismatch"
		))
			return false;
		TW_SmokeProfileSnapshot masterProfile = m_Smoke.GetRainbowMasterProfile();
		if (!Require(
			m_Smoke.EnsureRainbowMasterReady()
				&& rainbow.GetMasterParticleEffect() == MASTER_PTC
				&& masterProfile && masterProfile.IsValid()
				&& masterProfile.GetSourceParticleEffect() == MASTER_PTC
				&& masterProfile.GetEmitterCount() > 0,
			scope,
			"master_profile_invalid"
		))
			return false;
		if (!Require(
			m_Smoke.GetRainbowOccurrenceCount() == expectedPointCount
				&& ExpectedRainbowPointCount(
					m_Provider.GetZoneShape(),
					rainbow.GetSpacing(),
					configuration.GetMaximumOccurrences()
				) == expectedPointCount
				&& m_Smoke.GetRegularOccurrenceRootCount() > 0
				&& m_Smoke.GetActiveOccurrenceCount() <= 64
				&& m_Smoke.GetActiveParticleChildCount()
					>= expectedPointCount
				&& m_Smoke.GetRootSpawnFailureCount() == 0
				&& m_Smoke.GetConfiguredSpawnBatchSize()
					== FULL_BATCH_SIZE
				&& m_Smoke.GetCompletedSpawnBatchCount() > 1
				&& m_Smoke.GetLargestSpawnBatchCount() > 0
				&& m_Smoke.GetLargestSpawnBatchCount()
					<= FULL_BATCH_SIZE
				&& !m_Smoke.IsBuildPending()
				&& !m_Smoke.IsRainbowGeometryCheckScheduled(),
			scope,
			"occurrence_cap_batch_or_settle_contract_failed"
		))
			return false;
		return ValidateRegularGroups(false, true)
			&& ValidateRainbowAssembly(expectedPointCount);
	}

	protected bool ValidateRainbowAssembly(int expectedCount)
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (!Require(
			occurrences.Count() == expectedCount,
			"rainbow_assembly",
			"diagnostic_occurrence_count_mismatch"
		))
			return false;

		// The production component asks TastyWax for the same ring; predicting
		// colors any other way would test a second implementation rather than
		// the one the curtain actually uses.
		TW_StaticSmokeHueRing ring =
			TW_StaticSmokePalette.SelectHueRing(1, 1, expectedCount);
		if (!Require(
			ring && ring.IsValid(),
			"rainbow_assembly",
			"vivid_hue_ring_unavailable"
		))
			return false;

		ref array<IEntity> uniqueEntities = {};
		TW_SmokeProfileSnapshot masterProfile = m_Smoke.GetRainbowMasterProfile();
		for (int index = 0; index < occurrences.Count(); index++)
		{
			RV_CurtainRainbowOccurrenceDiagnostics occurrence =
				occurrences[index];
			if (!Require(
				occurrence && occurrence.GetEntity()
					&& occurrence.GetEmitter(),
				"rainbow_assembly",
				string.Format(
					"occurrence_%1_runtime_handles_missing",
					index
				)
			))
				return false;
			IEntity entity = occurrence.GetEntity();
			TW_ChromaticSmokeEmitterComponent emitter =
				occurrence.GetEmitter();
			int red;
			int green;
			int blue;
			ring.GetRGB255(index, red, green, blue);
			bool entityContract = !entity.IsDeleted()
				&& uniqueEntities.Find(entity) < 0;
			bool occurrenceContract = occurrence.GetSequenceIndex() == index
				&& occurrence.HasPresentationPosition()
				&& occurrence.GetRed() == red
				&& occurrence.GetGreen() == green
				&& occurrence.GetBlue() == blue;
			bool emitterLifecycle = emitter
				&& emitter.IsEnabled()
				&& emitter.IsEmissionRequested()
				&& emitter.IsInitialized();
			bool emitterWiring = emitter.GetOrCreateProfileSnapshot()
					== masterProfile
				&& SelectedRGBMatches(emitter, red, green, blue);
			if (!Require(
				entityContract && occurrenceContract
					&& emitterLifecycle && emitterWiring,
				"rainbow_assembly",
				string.Format("occurrence_%1_contract_mismatch", index)
			))
				return false;
			uniqueEntities.Insert(entity);

			TW_StaticSmokeSelection selection = emitter.GetSelectedColor();
			int resolvedRed;
			int resolvedGreen;
			int resolvedBlue;
			if (selection)
				selection.GetResolvedRGB(resolvedRed, resolvedGreen, resolvedBlue);
			vector selectedRGB = emitter.GetSelectedRGB01();
			bool resolvedRGBMatches =
				IsNear(selectedRGB[0], resolvedRed / 255.0)
				&& IsNear(selectedRGB[1], resolvedGreen / 255.0)
				&& IsNear(selectedRGB[2], resolvedBlue / 255.0);
			ref array<int> resourceIndices = {};
			emitter.GetActiveResourceIndices(resourceIndices);
			ref array<ParticleEffectEntity> effects = {};
			emitter.GetActiveEffects(effects);
			if (!Require(
				selection && selection.IsValid()
					&& resolvedRGBMatches
					&& resourceIndices.Count() == 1
					&& resourceIndices[0] == selection.GetResourceIndex()
					&& effects.Count() == 1
					&& emitter.GetMaterializedEffectCount()
						== 1
					&& EffectsHaveParticles(effects),
				"rainbow_assembly",
				string.Format("occurrence_%1_materialization_mismatch", index)
			))
				return false;
		}
		if (!Require(
			occurrences[0].GetRed() == 255
				&& occurrences[0].GetGreen() == 0
				&& occurrences[0].GetBlue() == 0
				&& (occurrences[expectedCount - 1].GetRed() != 255
					|| occurrences[expectedCount - 1].GetGreen() != 0
					|| occurrences[expectedCount - 1].GetBlue() != 0),
			"rainbow_assembly",
			"rainbow_loop_duplicated_red_endpoint"
		))
			return false;
		return true;
	}

	protected bool ValidateRainbowColors(int expectedCount)
	{
		RV_CurtainSmokeConfiguration smokeConfiguration =
			m_Smoke.GetResolvedSmokeConfiguration();
		RV_CurtainPlasmaConfiguration rainbow;
		if (smokeConfiguration)
			rainbow = smokeConfiguration.GetPlasma();
		if (!rainbow)
			return false;

		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.Count() != expectedCount)
			return false;

		TW_StaticSmokeHueRing ring = TW_StaticSmokePalette.SelectHueRing(
			rainbow.GetSaturation(),
			rainbow.GetValue(),
			expectedCount
		);
		if (!ring || !ring.IsValid())
			return false;
		for (int index = 0; index < expectedCount; index++)
		{
			int red;
			int green;
			int blue;
			ring.GetRGB255(index, red, green, blue);
			RV_CurtainRainbowOccurrenceDiagnostics occurrence =
				occurrences[index];
			if (!occurrence
				|| occurrence.GetRed() != red
				|| occurrence.GetGreen() != green
				|| occurrence.GetBlue() != blue
				|| !SelectedRGBMatches(
					occurrence.GetEmitter(),
					red,
					green,
					blue
				))
			{
				return false;
			}
		}
		return true;
	}

	protected bool ValidateRegularGroups(
		bool expectSkyFailure,
		bool expectMultipleGroups)
	{
		ref array<ref RV_CurtainSmokeRuntimeGroupDiagnostics> groups = {};
		m_Smoke.GetRuntimeGroupDiagnostics(groups);
		int expectedGroupCount = 1;
		if (expectMultipleGroups)
			expectedGroupCount = 4;
		if (groups.Count() != expectedGroupCount)
			return false;

		ref array<string> seenKeys = {};
		int successfulGroups;
		int spawnedChildren;
		foreach (RV_CurtainSmokeRuntimeGroupDiagnostics group : groups)
		{
			if (!group)
				return false;
			string key = group.GetKey();
			if (key.IsEmpty() || seenKeys.Find(key) >= 0)
				return false;
			seenKeys.Insert(key);
			if (!expectMultipleGroups && key != "smoke_3")
				return false;

			if (key == "smoke_0" && expectSkyFailure)
			{
				if (group.IsValid()
					|| !group.GetParticleEffect().IsEmpty()
					|| group.GetFailures() != 1
					|| group.GetFailureReason()
						!= "missing_particle_effect"
					|| group.GetSpawnedChildren() != 0)
				{
					return false;
				}
				continue;
			}

			ResourceName expectedEffect = GetExpectedRegularEffect(key);
			if (!group.IsValid()
				|| group.GetFailures() != 0
				|| group.GetSpawnedChildren() <= 0
				|| expectedEffect.IsEmpty()
				|| group.GetParticleEffect() != expectedEffect)
			{
				return false;
			}
			Resource resource = Resource.Load(group.GetParticleEffect());
			if (!resource || !resource.IsValid())
				return false;
			spawnedChildren += group.GetSpawnedChildren();
			successfulGroups++;
		}

		int expectedSuccessfulGroups = expectedGroupCount;
		if (expectSkyFailure)
			expectedSuccessfulGroups--;
		return successfulGroups == expectedSuccessfulGroups
			&& spawnedChildren
				== m_Smoke.GetActiveParticleChildCount()
					- m_Smoke.GetRainbowOccurrenceCount()
					- m_Smoke.GetStaticRainbowOccurrenceCount();
	}

	protected ResourceName GetExpectedRegularEffect(string key)
	{
		if (key == "smoke_0")
			return SKY_PTC;
		if (key == "smoke_1")
			return GROUND_PTC;
		if (key == "smoke_2")
			return OUTER_WALL_PTC;
		if (key == "smoke_3")
			return INNER_WALL_PTC;
		return "";
	}

	protected bool HaveMaterializedRainbow(int expectedCount)
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.Count() != expectedCount)
			return false;
		foreach (RV_CurtainRainbowOccurrenceDiagnostics occurrence :
			occurrences)
		{
			if (!occurrence || !occurrence.GetEmitter()
				|| !occurrence.GetEmitter().IsInitialized())
			{
				return false;
			}
			ref array<ParticleEffectEntity> effects = {};
			occurrence.GetEmitter().GetActiveEffects(effects);
			if (effects.IsEmpty()
				|| !EffectsHaveParticles(effects))
			{
				return false;
			}
		}
		return true;
	}

	protected bool HaveMaterializedStaticRainbow(int expectedCount)
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetStaticRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.Count() != expectedCount)
			return false;
		TW_StaticSmokeHueRing ring = TW_StaticSmokePalette.SelectHueRing(1, 1,
			expectedCount);
		if (!ring || !ring.IsValid())
			return false;
		foreach (int index, RV_CurtainRainbowOccurrenceDiagnostics occurrence : occurrences)
		{
			if (!occurrence || !occurrence.GetEmitter()
				|| !occurrence.GetEmitter().IsInitialized()
				|| occurrence.GetEmitter().UsesPhysicsPuffs())
				return false;
			int red;
			int green;
			int blue;
			ring.GetRGB255(index, red, green, blue);
			if (!SelectedRGBMatches(occurrence.GetEmitter(), red, green, blue))
				return false;
			ref array<ParticleEffectEntity> effects = {};
			occurrence.GetEmitter().GetActiveEffects(effects);
			if (effects.IsEmpty() || !EffectsHaveParticles(effects))
				return false;
		}
		return true;
	}

	protected bool EffectsHaveParticles(notnull array<ParticleEffectEntity> effects)
	{
		foreach (ParticleEffectEntity effect : effects)
		{
			if (!effect || effect.IsDeleted())
				return false;
			Particles particles = effect.GetParticles();
			if (!particles || particles.GetNumEmitters() < 1)
				return false;
		}
		return true;
	}

	protected bool SelectedRGBMatches(
		TW_ChromaticSmokeEmitterComponent emitter,
		int red,
		int green,
		int blue)
	{
		if (!emitter)
			return false;
		TW_StaticSmokeSelection selection = emitter.GetSelectedColor();
		if (!selection || !selection.IsValid())
			return false;
		int requestedRed;
		int requestedGreen;
		int requestedBlue;
		selection.GetRequestedRGB(
			requestedRed,
			requestedGreen,
			requestedBlue
		);
		return requestedRed == red
			&& requestedGreen == green
			&& requestedBlue == blue;
	}

	protected bool IsSettled(
		string expectedZoneId,
		int expectedRainbowCount,
		bool expectRegular)
	{
		if (!m_Provider || !m_Smoke
			|| !m_Provider.IsReady()
			|| m_Provider.GetActiveZoneId() != expectedZoneId
			|| !m_Smoke.IsSmokeInitialized()
			|| m_Smoke.GetLastProviderSnapshotSerial()
				!= m_Provider.GetSnapshotSerial()
			|| m_Smoke.IsBuildPending()
			|| m_Smoke.IsRainbowGeometryCheckScheduled()
			|| m_Smoke.GetRainbowOccurrenceCount()
				!= expectedRainbowCount)
		{
			return false;
		}
		if (expectRegular)
			return m_Smoke.GetRegularOccurrenceRootCount() > 0;
		return m_Smoke.GetRegularOccurrenceRootCount() == 0;
	}

	protected void CaptureRainbow()
	{
		m_aCapturedEntities.Clear();
		m_aCapturedPositions.Clear();
		m_aCapturedRed.Clear();
		m_aCapturedGreen.Clear();
		m_aCapturedBlue.Clear();
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		foreach (RV_CurtainRainbowOccurrenceDiagnostics occurrence :
			occurrences)
		{
			m_aCapturedEntities.Insert(occurrence.GetEntity());
			m_aCapturedPositions.Insert(occurrence.GetPresentationPosition());
			m_aCapturedRed.Insert(occurrence.GetRed());
			m_aCapturedGreen.Insert(occurrence.GetGreen());
			m_aCapturedBlue.Insert(occurrence.GetBlue());
		}
	}

	protected void CaptureRuntimeEntities()
	{
		CaptureRainbow();
		m_aCapturedRegularRoots.Clear();
		m_aCapturedStaticEntities.Clear();
		m_aCapturedParticleEffects.Clear();
		m_Smoke.GetRegularOccurrenceRoots(m_aCapturedRegularRoots);
		foreach (IEntity root : m_aCapturedRegularRoots)
		{
			for (IEntity child = root.GetChildren(); child; child = child.GetSibling())
				m_aCapturedParticleEffects.Insert(child);
		}
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		int plasmaCount = occurrences.Count();
		m_Smoke.GetStaticRainbowOccurrenceDiagnostics(occurrences);
		foreach (int index, RV_CurtainRainbowOccurrenceDiagnostics occurrence : occurrences)
		{
			if (!occurrence || !occurrence.GetEmitter())
				continue;
			if (index >= plasmaCount)
				m_aCapturedStaticEntities.Insert(occurrence.GetEntity());
			ref array<ParticleEffectEntity> effects = {};
			occurrence.GetEmitter().GetActiveEffects(effects);
			foreach (ParticleEffectEntity effect : effects)
			{
				if (effect)
					m_aCapturedParticleEffects.Insert(effect);
			}
		}
	}

	protected bool MatchesCapturedRainbow(
		bool comparePosition,
		bool compareColor)
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.Count() != m_aCapturedEntities.Count())
			return false;
		for (int index = 0; index < occurrences.Count(); index++)
		{
			RV_CurtainRainbowOccurrenceDiagnostics occurrence =
				occurrences[index];
			if (!occurrence
				|| occurrence.GetEntity() != m_aCapturedEntities[index])
				return false;
			if (comparePosition
				&& vector.Distance(
					occurrence.GetPresentationPosition(),
					m_aCapturedPositions[index]
				) > POSITION_TOLERANCE)
				return false;
			if (compareColor
				&& (occurrence.GetRed() != m_aCapturedRed[index]
					|| occurrence.GetGreen() != m_aCapturedGreen[index]
					|| occurrence.GetBlue() != m_aCapturedBlue[index]))
				return false;
		}
		return true;
	}

	protected bool MatchesCapturedTranslation(vector translation)
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.Count() != m_aCapturedEntities.Count())
			return false;
		for (int index = 0; index < occurrences.Count(); index++)
		{
			RV_CurtainRainbowOccurrenceDiagnostics occurrence =
				occurrences[index];
			if (!occurrence
				|| occurrence.GetEntity() != m_aCapturedEntities[index]
				|| occurrence.GetRed() != m_aCapturedRed[index]
				|| occurrence.GetGreen() != m_aCapturedGreen[index]
				|| occurrence.GetBlue() != m_aCapturedBlue[index])
				return false;
			vector delta = occurrence.GetPresentationPosition()
				- m_aCapturedPositions[index];
			if (!IsNear(delta[0], translation[0], POSITION_TOLERANCE)
				|| !IsNear(delta[2], translation[2], POSITION_TOLERANCE))
				return false;
		}
		return true;
	}

	protected bool SharedCapturedIdentitiesRemain()
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (occurrences.Count() < m_aCapturedEntities.Count())
			return false;
		for (int index = 0; index < m_aCapturedEntities.Count(); index++)
		{
			if (occurrences[index].GetEntity() != m_aCapturedEntities[index])
				return false;
		}
		return true;
	}

	protected bool ShrunkRainbowReusesPrefixAndDeletesTail(int retainedCount)
	{
		ref array<ref RV_CurtainRainbowOccurrenceDiagnostics> occurrences = {};
		m_Smoke.GetRainbowOccurrenceDiagnostics(occurrences);
		if (retainedCount < 0 || occurrences.Count() != retainedCount
			|| m_aCapturedEntities.Count() <= retainedCount)
		{
			return false;
		}
		for (int index = 0; index < retainedCount; index++)
		{
			if (!occurrences[index]
				|| occurrences[index].GetEntity()
					!= m_aCapturedEntities[index])
			{
				return false;
			}
		}
		int removedIndex = retainedCount;
		while (removedIndex < m_aCapturedEntities.Count())
		{
			IEntity removed = m_aCapturedEntities[removedIndex];
			if (removed && !removed.IsDeleted())
				return false;
			removedIndex++;
		}
		return true;
	}

	protected bool CapturedEntitiesAreDeleted()
	{
		foreach (IEntity entity : m_aCapturedEntities)
		{
			if (entity && !entity.IsDeleted())
				return false;
		}
		foreach (IEntity staticEntity : m_aCapturedStaticEntities)
		{
			if (staticEntity && !staticEntity.IsDeleted())
				return false;
		}
		if (!CapturedRegularRootsAreDeleted())
			return false;
		foreach (IEntity effect : m_aCapturedParticleEffects)
		{
			if (effect && !effect.IsDeleted())
				return false;
		}
		return true;
	}

	protected bool CapturedRegularRootsAreDeleted()
	{
		foreach (IEntity regularRoot : m_aCapturedRegularRoots)
		{
			if (regularRoot && !regularRoot.IsDeleted())
				return false;
		}
		return true;
	}

	protected RV_ZonePolygon BuildLiveShape(float scale, vector translation)
	{
		return BuildShape(m_aLiveBaseVertices, scale, translation);
	}

	protected RV_ZonePolygon BuildShape(
		notnull array<vector> sourceVertices,
		float scale,
		vector translation)
	{
		vector centre;
		foreach (vector vertex : sourceVertices)
			centre += vertex;
		if (!sourceVertices.IsEmpty())
			centre /= sourceVertices.Count();

		ref array<vector> vertices = {};
		foreach (vector source : sourceVertices)
		{
			vertices.Insert(
				centre + ((source - centre) * scale) + translation
			);
		}
		RV_ZonePolygon shape = new RV_ZonePolygon();
		shape.Configure(vertices);
		return shape;
	}

	protected int ExpectedRainbowPointCount(
		RV_ZoneShape shape,
		float spacing,
		int maximum)
	{
		if (!shape || !shape.IsValid())
			return 0;
		float actualSpacing;
		int requested =
			RV_RainbowSmokeEmitterLayout.CalculateRequiredEmitterCount(
				shape.GetBoundaryLength(),
				spacing,
				actualSpacing
			);
		return Math.Min(requested, maximum);
	}

	protected bool IsNear(
		float actual,
		float expected,
		float tolerance = FLOAT_TOLERANCE)
	{
		return Math.AbsFloat(actual - expected) <= tolerance;
	}

	protected bool Require(
		bool condition,
		string scope,
		string failureReason)
	{
		if (condition)
		{
			m_iPassed++;
			return true;
		}
		Fail(scope, failureReason);
		return false;
	}

	protected void RecordCasePass(string caseName)
	{
		PrintFormat(
			"RV_CURTAIN_SMOKE_IT event=case_pass case=%1",
			caseName
		);
	}

	protected void Fail(string scope, string failureReason)
	{
		if (m_bFinished)
			return;
		m_iFailed++;
		PrintFormat(
			"RV_CURTAIN_SMOKE_IT event=case_fail state=%1 reason=%2",
			scope,
			failureReason,
			level: LogLevel.ERROR
		);
		Finish();
	}

	protected void Finish()
	{
		if (m_bFinished)
			return;
		m_bFinished = true;
		m_eState = RV_ECurtainSmokeIntegrationState.FINISHED;
		CleanUpValidation();
		string result = "pass";
		LogLevel level = LogLevel.NORMAL;
		if (m_iFailed > 0)
		{
			result = "fail";
			level = LogLevel.ERROR;
		}
		PrintFormat(
			"RV_CURTAIN_SMOKE_IT event=complete result=%1 passed=%2 failed=%3",
			result,
			m_iPassed,
			m_iFailed,
			level: level
		);
	}

	protected void SetState(RV_ECurtainSmokeIntegrationState state)
	{
		m_eState = state;
		m_iStatePolls = 0;
		PrintFormat(
			"RV_CURTAIN_SMOKE_IT event=state state=%1",
			GetStateName()
		);
	}

	protected string GetStateName()
	{
		switch (m_eState)
		{
			case RV_ECurtainSmokeIntegrationState.WAIT_FULL_BUILD:
				return "full_build";
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_UNCHANGED:
				return "live_unchanged";
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_TRANSLATION:
				return "live_translation";
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_RESIZE:
				return "live_resize";
			case RV_ECurtainSmokeIntegrationState.WAIT_LIVE_SHRINK:
				return "live_shrink";
			case RV_ECurtainSmokeIntegrationState.WAIT_INVALID_CLEAR:
				return "invalid_clear";
			case RV_ECurtainSmokeIntegrationState.WAIT_RESTORED:
				return "restored";
			case RV_ECurtainSmokeIntegrationState.WAIT_RUNTIME_CLEAR:
				return "runtime_clear";
			case RV_ECurtainSmokeIntegrationState.WAIT_RUNTIME_RESTORE:
				return "runtime_restore";
			case RV_ECurtainSmokeIntegrationState.WAIT_INITIAL_BUILD:
				return "initial_build";
			case RV_ECurtainSmokeIntegrationState.WAIT_INITIAL_TRANSLATION:
				return "initial_translation";
			case RV_ECurtainSmokeIntegrationState.WAIT_REGULAR_ONLY:
				return "regular_only";
			case RV_ECurtainSmokeIntegrationState.WAIT_RANGE_EXIT:
				return "camera_range_exit";
			case RV_ECurtainSmokeIntegrationState.WAIT_RANGE_RETURN:
				return "camera_range_return";
			case RV_ECurtainSmokeIntegrationState.WAIT_PARTIAL_FAILURE:
				return "partial_failure";
			case RV_ECurtainSmokeIntegrationState.WAIT_SMOKE_DISABLED:
				return "smoke_disabled";
			case RV_ECurtainSmokeIntegrationState.WAIT_FINAL_FULL:
				return "final_full";
			case RV_ECurtainSmokeIntegrationState.WAIT_RAINBOW_MASTER_FAILURE:
				return "rainbow_master_failure";
			case RV_ECurtainSmokeIntegrationState.WAIT_RAINBOW_MASTER_RESTORE:
				return "rainbow_master_restore";
		}
		return "none";
	}

	protected void SchedulePoll()
	{
		if (m_bFinished || !GetGame())
			return;
		GetGame().GetCallqueue().CallLater(
			PollState,
			POLL_INTERVAL_MS,
			false
		);
	}

	protected void CleanUpValidation()
	{
		if (!GetGame())
			return;
		if (m_RangeCamera)
		{
			if (m_PreviousCamera && GetGame().GetCameraManager().CurrentCamera() == m_RangeCamera)
				GetGame().GetCameraManager().SetCamera(m_PreviousCamera);
			delete m_RangeCamera;
		}
		GetGame().GetCallqueue().Remove(BeginValidation);
		GetGame().GetCallqueue().Remove(BeginHeadlessValidation);
		GetGame().GetCallqueue().Remove(CompleteHeadlessValidation);
		GetGame().GetCallqueue().Remove(PollState);
	}
}
