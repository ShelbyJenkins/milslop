// Vehicle impairment, damage and feedback share a boundary window and strength
// curve. Impairment is a deceleration with no mass term (mass cancels out
// of impulse / mass), so one authored value covers every vehicle type, and it
// keeps separate horizontal and vertical budgets so a fast aircraft cannot
// spend the whole budget on airspeed and keep its climb rate. Every
// Vehicle*Simulation power setter is locked to one vehicle category, so this
// impulse is the only lever that spans all of them.

class RV_RuleVehicleEffectsState
{
	IEntity m_Vehicle;
	EntityID VehicleID = EntityID.INVALID;
	float Strength;
	float LastLoggedStrength = -1;

	// Attached lazily: impairment and feedback can track a vehicle that has no
	// usable damage contract.
	SCR_DamageManagerComponent DamageManager;
	HitZone HealthHitZone;
	float BaselineTrueDPS;
	float LastAppliedTrueDPS = -1;

	IEntity FeedbackAnchor;
	RV_VehicleDamageFeedbackComponent FeedbackComponent;
	float LastFeedbackStrength = -1;
	// Replicated with the strength, so every peer sizes and places the corona
	// without reaching the vehicle through a parent link that may not have
	// arrived yet.
	vector FeedbackFootprint;
	vector LastFeedbackLocalAnchor;
	vector LastFeedbackCoronaOffset;
	// The authored Engine sound point, read once at anchor spawn.
	bool FeedbackHasEnginePoint;
	vector FeedbackEnginePoint;

	float LastAppliedDeceleration;

	// Low-pass filtered climb rate. Opposing instantaneous upward motion is a
	// ratchet: descent is never opposed, so waves and suspension travel lose
	// every upward half-cycle and the vehicle sinks. A sustained climb survives
	// the filter; several-Hz motion does not.
	float ClimbFiltered;
	IEntity Driver;

	// Horizontal unit vector away from the play area, valid while HasOutward.
	vector Outward = vector.Zero;
	bool HasOutward;
	float DirectionScale = 1;

	void RV_RuleVehicleEffectsState(IEntity vehicle)
	{
		m_Vehicle = vehicle;
		VehicleID = vehicle.GetID();
	}

	void ResetImpairment()
	{
		ClimbFiltered = 0;
		DirectionScale = 1;
		LastAppliedDeceleration = 0;
		HasOutward = false;
	}

	bool HasDamageContract()
	{
		return DamageManager != null && HealthHitZone != null;
	}

	void AttachDamageContract(notnull SCR_DamageManagerComponent damageManager, notnull HitZone healthHitZone)
	{
		DamageManager = damageManager;
		HealthHitZone = healthHitZone;
		BaselineTrueDPS = healthHitZone.GetDamageOverTime(EDamageType.TRUE);
		LastAppliedTrueDPS = -1;
	}

	void DetachDamageContract()
	{
		DamageManager = null;
		HealthHitZone = null;
		BaselineTrueDPS = 0;
		LastAppliedTrueDPS = -1;
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Unified vehicle impairment, damage and feedback across one authored Outer Bounds percentage window")]
class RV_RuleVehicleEffectsComponentClass : RV_RuntimeRuleComponentClass
{
}

class RV_RuleVehicleEffectsComponent : RV_RuntimeRuleComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Log detailed runtime events for diagnostics.", category: "Debug")]
	protected bool m_bDebugLogging;

	protected static const float RV_VEHICLE_EFFECTS_DPS_EPSILON = 0.0001;
	protected static const float RV_VEHICLE_EFFECTS_LOG_STRENGTH_STEP = 0.1;
	protected static const float RV_VEHICLE_EFFECTS_BOUNDS_EPSILON = 0.001;
	protected static const float RV_VEHICLE_EFFECTS_ANCHOR_MOVE_EPSILON = 0.02;
	protected static const int RV_VEHICLE_EFFECTS_FEEDBACK_STAGES = 10;
	protected static const float RV_VEHICLE_EFFECTS_MINIMUM_SPEED = 0.05;
	protected static const int RV_VEHICLE_EFFECTS_MIN_TICK_MS = 100;
	protected static const float RV_VEHICLE_EFFECTS_CLIMB_FILTER_SECONDS = 1.5;
	protected static const float RV_VEHICLE_EFFECTS_MIN_EXPONENT = 0.01;
	protected static const float RV_VEHICLE_EFFECTS_DIRECTION_SLEW_PER_SECOND = 2;

	protected ref RV_VehicleEffectsSettings m_Settings;
	protected ref array<IEntity> m_aCandidates = {};
	protected ref RV_BoundaryPositionSample m_Sample = new RV_BoundaryPositionSample();
	protected ref Resource m_FeedbackResource;
	protected bool m_bFeedbackResourceFailureLogged;
	// With a path zone's moving wall a vehicle can be in two zones: the first to
	// affect it keeps it until it clears it.
	protected static ref map<IEntity, RV_RuleVehicleEffectsComponent> s_mVehicleOwners =
		new map<IEntity, RV_RuleVehicleEffectsComponent>();
	protected ref map<IEntity, ref RV_RuleVehicleEffectsState> m_mVehicleStates =
		new map<IEntity, ref RV_RuleVehicleEffectsState>();

	override protected bool ShouldRunOnThisMachine() { return true; }

	override protected string GetRuleLogTag() { return "RV_VEHICLE_EFFECTS"; }

	override protected bool ConfigureRule(RV_ZoneConfigurationComponent configuration)
	{
		m_Settings = configuration.GetVehicleEffects();
		// The master flag and every individual effect being off are the same
		// outcome: nothing to run, and no reason to hold a membership slot.
		if (!m_Settings || !configuration.GetRulesEnabled() || !m_Settings.m_bVehicleEffectsEnabled)
			return false;
		if (!m_Settings.m_bVehicleImpairmentEnabled && (!Replication.IsServer()
			|| (!m_Settings.m_bVehicleDamageEnabled && !m_Settings.m_bVehicleFeedbackEnabled)))
			return false;

		return ValidateConfiguration();
	}

	protected bool ValidateConfiguration()
	{
		float start = m_Settings.m_fVehicleEffectsStartPercentage;
		float end = m_Settings.m_fVehicleEffectsEndPercentage;
		if (start < 0 || start > 100 || end < 0 || end > 100 || end <= start)
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=invalid_configuration reason=percentage_window startPercentage=%1 endPercentage=%2",
				start, end, level: LogLevel.ERROR);
			return false;
		}

		// An exponent of zero would make Math.Pow return 1 for every positive
		// position, turning the ramp into a step at the start percentage. The
		// authored range forbids it, but an EditBox range is only a UI hint.
		if (m_Settings.m_fVehicleEffectsStrengthExponent < RV_VEHICLE_EFFECTS_MIN_EXPONENT)
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=invalid_configuration reason=exponent_not_positive exponent=%1",
				m_Settings.m_fVehicleEffectsStrengthExponent, level: LogLevel.ERROR);
			return false;
		}

		// Each effect is only validated when it is switched on, so a stale value
		// in a disabled group cannot take down the other two.
		float drag = m_Settings.m_fVehicleImpairmentDragCoefficient;
		float maximumDeceleration = m_Settings.m_fVehicleImpairmentMaximumDeceleration;
		if (m_Settings.m_bVehicleImpairmentEnabled && (drag <= 0 || maximumDeceleration <= 0))
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=invalid_configuration reason=impairment_no_effect dragCoefficient=%1 maximumDeceleration=%2",
				drag, maximumDeceleration, level: LogLevel.ERROR);
			return false;
		}

		float fraction = m_Settings.m_fMaximumVehicleDamageFractionPerSecond;
		if (m_Settings.m_bVehicleDamageEnabled && (fraction < 0 || fraction > 1))
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=invalid_configuration reason=invalid_maximum_fraction_per_second value=%1",
				fraction, level: LogLevel.ERROR);
			return false;
		}

		float volume = m_Settings.m_fVehicleFeedbackSoundVolume;
		if (m_Settings.m_bVehicleFeedbackEnabled && (volume < 0 || volume > 1))
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=invalid_configuration reason=invalid_sound_volume value=%1",
				volume, level: LogLevel.ERROR);
			return false;
		}

		return true;
	}

	override protected bool StartRule(out string retryReason)
	{
		int interval = Math.Max(m_Settings.m_iVehicleEffectsTickIntervalMs, RV_VEHICLE_EFFECTS_MIN_TICK_MS);
		if (Replication.IsServer())
		{
			if (!ResolveMembership(retryReason))
				return false;
			if (!RegisterMembershipConsumer(RV_ERuleMembershipLane.SERVER_VEHICLE, interval))
			{
				retryReason = "membership_registration_refused";
				return false;
			}
		}

		if (m_Settings.m_bVehicleImpairmentEnabled)
			GetGame().OnWorldSimulatePhysicsInvoker().Insert(StepVehicles);
		LogReady(interval);
		return true;
	}

	override protected void StopRule(string reason)
	{
		if (GetGame()) GetGame().OnWorldSimulatePhysicsInvoker().Remove(StepVehicles);
		m_aCandidates.Clear();
		ClearAllVehicleStates(reason);
		m_FeedbackResource = null;
		m_bFeedbackResourceFailureLogged = false;
	}

	protected void LogReady(int interval)
	{
		PrintFormat("RV_VEHICLE_EFFECTS event=ready tickMs=%1 window=%2..%3 exponent=%4 impairment=%5 damage=%6 feedback=%7",
			interval, m_Settings.m_fVehicleEffectsStartPercentage, m_Settings.m_fVehicleEffectsEndPercentage,
			m_Settings.m_fVehicleEffectsStrengthExponent, m_Settings.m_bVehicleImpairmentEnabled,
			m_Settings.m_bVehicleDamageEnabled, m_Settings.m_bVehicleFeedbackEnabled, level: LogLevel.DEBUG);
		if (m_Settings.m_bVehicleImpairmentEnabled)
		{
			if (m_bDebugLogging)
				PrintFormat("RV_VEHICLE_EFFECTS event=ready_impairment dragCoefficient=%1 maximumDeceleration=%2 resistClimb=%3 maximumClimbDeceleration=%4 inboundScale=%5 filterSeconds=%6 directionTracking=%7",
					m_Settings.m_fVehicleImpairmentDragCoefficient, m_Settings.m_fVehicleImpairmentMaximumDeceleration,
					m_Settings.m_bVehicleImpairmentResistClimb, m_Settings.m_fVehicleImpairmentMaximumClimbDeceleration,
					m_Settings.m_fVehicleImpairmentInboundScale, RV_VEHICLE_EFFECTS_CLIMB_FILTER_SECONDS,
					m_Settings.m_fVehicleImpairmentInboundScale != 1, level: LogLevel.DEBUG);
		}
		if (m_Settings.m_bVehicleDamageEnabled || m_Settings.m_bVehicleFeedbackEnabled)
		{
			if (m_bDebugLogging)
				PrintFormat("RV_VEHICLE_EFFECTS event=ready_damage maximumFractionPerSecond=%1 soundVolume=%2",
					m_Settings.m_fMaximumVehicleDamageFractionPerSecond, m_Settings.m_fVehicleFeedbackSoundVolume, level: LogLevel.DEBUG);
		}
	}

	protected void ResolveDirection(RV_RuleVehicleEffectsState state, RV_ZoneShape shape, vector position)
	{
		vector inward;
		bool firstResolve = !state.HasOutward;
		state.HasOutward = shape.GetBoundaryInwardNormal(position, inward);
		if (!state.HasOutward) return;
		state.Outward = -inward;
		if (m_bDebugLogging && firstResolve)
			PrintFormat("RV_VEHICLE_EFFECTS event=outward vehicle=%1 outward=%2", state.VehicleID, state.Outward, level: LogLevel.DEBUG);
	}

	override void OnServerVehicleBoundaryPass(RV_VehicleBoundaryPass pass)
	{
		if (!m_bMembershipRegistered || !m_bRunning)
			return;

		m_aCandidates.Clear();
		if (!pass || !pass.IsAvailable())
		{
			ClearAllVehicleStates("boundary_unavailable");
			return;
		}

		map<IEntity, bool> observedVehicles = new map<IEntity, bool>();
		for (int index = 0; index < pass.GetCount(); index++)
		{
			RV_VehicleBoundaryObservation observation = pass.Get(index);
			if (!observation)
				continue;

			IEntity vehicle = observation.GetVehicle();
			if (vehicle)
				observedVehicles.Set(vehicle, true);
			EvaluateVehicleObservation(observation);
		}

		bool deleted;
		array<IEntity> staleVehicles = {};
		foreach (IEntity trackedVehicle, RV_RuleVehicleEffectsState trackedState : m_mVehicleStates)
		{
			if (!trackedVehicle || trackedVehicle.IsDeleted())
				deleted = true;
			else if (!observedVehicles.Contains(trackedVehicle))
				staleVehicles.Insert(trackedVehicle);
		}
		if (deleted)
			PruneDeletedVehicleStates();
		foreach (IEntity staleVehicle : staleVehicles)
			ClearVehicleState(staleVehicle, "vehicle_not_in_membership_batch");
	}

	protected void EvaluateVehicleObservation(RV_VehicleBoundaryObservation observation)
	{
		if (!observation)
			return;

		IEntity vehicle = observation.GetVehicle();
		if (observation.GetStatus() != RV_EZoneMembershipStatus.RV_MEMBERSHIP_READY || !vehicle || vehicle.IsDeleted())
		{
			if (vehicle)
				ClearVehicleState(vehicle, "vehicle_unavailable");
			return;
		}

		// A driver can cross the boundary between membership passes. Also keep
		// unoccupied bodies close enough to coast into the band before the next pass.
		if (m_Settings.m_bVehicleImpairmentEnabled && vehicle.GetPhysics())
		{
			float interval = Math.Max(m_Settings.m_iVehicleEffectsTickIntervalMs, RV_VEHICLE_EFFECTS_MIN_TICK_MS) * 0.001;
			RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
			if ((replication && !replication.IsMaster()) || observation.GetSignedDistance() >= -2 - vehicle.GetPhysics().GetVelocity().Length() * interval)
				m_aCandidates.Insert(vehicle);
		}

		if (!observation.IsOutside())
		{
			ClearVehicleState(vehicle, "zone_reentered");
			return;
		}

		float percentage = observation.GetOutsideProgress01() * 100;
		float start = m_Settings.m_fVehicleEffectsStartPercentage;
		float linear = ResolveStrength(percentage, start, m_Settings.m_fVehicleEffectsEndPercentage);
		if (linear <= 0)
		{
			ClearVehicleState(vehicle, "below_start_percentage");
			return;
		}

		UpdateVehicle(vehicle, linear, observation.GetOutsideDistance(), percentage, observation.GetSnapshotSerial());
	}

	protected RV_RuleVehicleEffectsState TrackVehicle(IEntity vehicle)
	{
		RV_RuleVehicleEffectsState state = m_mVehicleStates.Get(vehicle);
		if (state) return state;
		RV_RuleVehicleEffectsComponent owner = s_mVehicleOwners.Get(vehicle);
		if (owner && owner != this)
			return null;
		s_mVehicleOwners.Set(vehicle, this);
		state = new RV_RuleVehicleEffectsState(vehicle);
		m_mVehicleStates.Set(vehicle, state);
		return state;
	}

	protected void UpdateVehicle(IEntity vehicle, float linear, float outsideDistance, float percentage,
		int snapshotSerial)
	{
		RV_RuleVehicleEffectsState state = TrackVehicle(vehicle);
		if (!state) return;
		bool created = state.Strength == 0;
		float strength = ShapeStrength(linear, m_Settings.m_fVehicleEffectsStrengthExponent);
		state.Strength = strength;

		float appliedDPS = -1;
		if (m_Settings.m_bVehicleDamageEnabled)
			appliedDPS = ApplyVehicleDamage(state, strength);

		if (m_Settings.m_bVehicleFeedbackEnabled)
		{
			// A wreck stays tracked and is still a vehicle root, so destruction
			// is the only thing that silences its corona and static bed.
			if (IsVehicleDestroyed(vehicle))
			{
				DestroyVehicleFeedback(state);
			}
			else if (created)
				CreateVehicleFeedback(state, strength);
			else
				UpdateVehicleFeedback(state, strength);
		}

		LogStrengthStep(state, outsideDistance, percentage, appliedDPS, snapshotSerial);
	}

	// The base damage manager covers wheeled, armored, rotary-wing and
	// fixed-wing vehicles alike.
	protected static HitZone ResolveHealthHitZone(IEntity vehicle, out SCR_DamageManagerComponent damageManager)
	{
		if (!vehicle || vehicle.IsDeleted())
			return null;

		damageManager = SCR_DamageManagerComponent.Cast(vehicle.FindComponent(SCR_DamageManagerComponent));
		if (!damageManager || damageManager.IsDestroyed())
			return null;

		HitZone healthHitZone = damageManager.GetDefaultHitZone();
		if (!healthHitZone || healthHitZone.IsProxy())
			return null;

		return healthHitZone;
	}

	protected static bool IsVehicleDestroyed(notnull IEntity vehicle)
	{
		SCR_DamageManagerComponent damageManager = SCR_DamageManagerComponent.Cast(
			vehicle.FindComponent(SCR_DamageManagerComponent));
		return damageManager && damageManager.IsDestroyed();
	}

	protected bool EnsureDamageContract(RV_RuleVehicleEffectsState state)
	{
		SCR_DamageManagerComponent damageManager;
		HitZone healthHitZone = ResolveHealthHitZone(state.m_Vehicle, damageManager);
		if (!healthHitZone)
		{
			ReleaseDamageContract(state);
			return false;
		}

		if (state.DamageManager == damageManager && state.HealthHitZone == healthHitZone)
			return true;

		// A contract swapped underneath us hands the old hit zone its baseline
		// back before the new one is adopted.
		ReleaseDamageContract(state);
		state.AttachDamageContract(damageManager, healthHitZone);
		return true;
	}

	protected void ReleaseDamageContract(RV_RuleVehicleEffectsState state)
	{
		if (!state || !state.HasDamageContract())
			return;

		RestoreBaseline(state);
		state.DetachDamageContract();
	}

	// Another system changed TRUE DOT while RainbowVeil was active. Its latest
	// value becomes the non-zone baseline.
	protected void AdoptExternalBaseline(RV_RuleVehicleEffectsState state, float currentTrueDPS)
	{
		if (state.LastAppliedTrueDPS >= 0
			&& Math.AbsFloat(currentTrueDPS - state.LastAppliedTrueDPS) > RV_VEHICLE_EFFECTS_DPS_EPSILON)
			state.BaselineTrueDPS = Math.Max(currentTrueDPS, 0);
	}

	protected float ApplyVehicleDamage(RV_RuleVehicleEffectsState state, float strength)
	{
		if (!EnsureDamageContract(state))
			return -1;

		HitZone healthHitZone = state.HealthHitZone;
		float currentTrueDPS = healthHitZone.GetDamageOverTime(EDamageType.TRUE);
		AdoptExternalBaseline(state, currentTrueDPS);

		float fraction = m_Settings.m_fMaximumVehicleDamageFractionPerSecond;
		float zoneDPS = ResolveZoneDPS(healthHitZone.GetMaxHealth(), fraction, strength);
		float appliedDPS = ResolveAppliedDPS(zoneDPS, state.BaselineTrueDPS);
		// The default hit zone is the authored global vehicle-health collector.
		// Applying this to every physical hit zone can crash the engine.
		if (Math.AbsFloat(currentTrueDPS - appliedDPS) > RV_VEHICLE_EFFECTS_DPS_EPSILON)
			SetTrueDamageOverTime(state, healthHitZone, currentTrueDPS, appliedDPS, "apply");
		state.LastAppliedTrueDPS = appliedDPS;
		return appliedDPS;
	}

	protected void RestoreBaseline(RV_RuleVehicleEffectsState state)
	{
		SCR_DamageManagerComponent damageManager;
		HitZone healthHitZone = ResolveHealthHitZone(state.m_Vehicle, damageManager);
		if (!healthHitZone || damageManager != state.DamageManager || healthHitZone != state.HealthHitZone)
			return;

		float currentTrueDPS = healthHitZone.GetDamageOverTime(EDamageType.TRUE);
		AdoptExternalBaseline(state, currentTrueDPS);

		float baselineTrueDPS = Math.Max(state.BaselineTrueDPS, 0);
		if (Math.AbsFloat(currentTrueDPS - baselineTrueDPS) > RV_VEHICLE_EFFECTS_DPS_EPSILON)
			SetTrueDamageOverTime(state, healthHitZone, currentTrueDPS, baselineTrueDPS, "restore");
	}

	protected void SetTrueDamageOverTime(notnull RV_RuleVehicleEffectsState state, notnull HitZone healthHitZone,
		float currentTrueDPS, float requestedTrueDPS, string operation)
	{
		if (m_bDebugLogging)
			PrintFormat("RV_VEHICLE_EFFECTS event=true_dot_write_begin vehicle=%1 operation=%2 currentDps=%3 requestedDps=%4",
				state.VehicleID, operation, currentTrueDPS, requestedTrueDPS, level: LogLevel.DEBUG);
		RV_ZoneMembershipMetrics.IncrementNativeEffectWrites();
		healthHitZone.SetDamageOverTime(EDamageType.TRUE, requestedTrueDPS);
		if (m_bDebugLogging)
			PrintFormat("RV_VEHICLE_EFFECTS event=true_dot_write_complete vehicle=%1 operation=%2 requestedDps=%3",
				state.VehicleID, operation, requestedTrueDPS, level: LogLevel.DEBUG);
	}

	protected void CreateVehicleFeedback(RV_RuleVehicleEffectsState state, float strength)
	{
		if (!state || !state.m_Vehicle || state.m_Vehicle.IsDeleted() || !GetGame() || !EnsureFeedbackResource())
			return;

		vector enginePoint;
		state.FeedbackHasEnginePoint = ResolveEngineSoundPoint(state.m_Vehicle, enginePoint);
		state.FeedbackEnginePoint = enginePoint + m_Settings.m_vVehicleFeedbackLocalOffset;
		vector localAnchor;
		vector coronaOffset;
		ResolveFeedbackPose(state, localAnchor, coronaOffset);
		vector boundsMinimum;
		vector boundsMaximum;
		state.m_Vehicle.GetBounds(boundsMinimum, boundsMaximum);
		vector footprint = ResolveFeedbackFootprint(boundsMinimum, boundsMaximum);

		EntitySpawnParams spawnParams = new EntitySpawnParams();
		spawnParams.Parent = state.m_Vehicle;
		spawnParams.TransformMode = ETransformMode.LOCAL;
		Math3D.MatrixIdentity4(spawnParams.Transform);
		spawnParams.Transform[3] = localAnchor;

		IEntity feedbackAnchor = GetGame().SpawnEntityPrefab(m_FeedbackResource, state.m_Vehicle.GetWorld(), spawnParams);
		if (!feedbackAnchor)
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=feedback_spawn_failed vehicle=%1 reason=spawn_failed prefab=%2",
				state.VehicleID, m_Settings.m_rVehicleFeedbackPrefab, level: LogLevel.ERROR);
			return;
		}

		RplComponent feedbackReplication = RplComponent.Cast(feedbackAnchor.FindComponent(RplComponent));
		RV_VehicleDamageFeedbackComponent feedbackComponent = RV_VehicleDamageFeedbackComponent.Cast(
			feedbackAnchor.FindComponent(RV_VehicleDamageFeedbackComponent));
		if (feedbackAnchor.GetParent() != state.m_Vehicle || !feedbackReplication || feedbackReplication.IsProxy()
			|| !feedbackComponent)
		{
			PrintFormat("RV_VEHICLE_EFFECTS event=feedback_spawn_failed vehicle=%1 reason=invalid_anchor_prefab prefab=%2",
				state.VehicleID, m_Settings.m_rVehicleFeedbackPrefab, level: LogLevel.ERROR);
			SCR_EntityHelper.DeleteEntityAndChildren(feedbackAnchor);
			return;
		}

		float feedbackStrength = ResolveFeedbackPresentationStrength(strength);
		state.FeedbackAnchor = feedbackAnchor;
		state.FeedbackComponent = feedbackComponent;
		state.LastFeedbackStrength = feedbackStrength;
		state.FeedbackFootprint = footprint;
		state.LastFeedbackLocalAnchor = localAnchor;
		state.LastFeedbackCoronaOffset = coronaOffset;
		PushFeedbackState(state);
		if (m_bDebugLogging)
			PrintFormat("RV_VEHICLE_EFFECTS event=feedback_spawned vehicle=%1 vehicleName=%2 localAnchor=%3 enginePoint=%4 coronaOffset=%5 footprint=%6 strength=%7",
				state.VehicleID, state.m_Vehicle.GetName(), localAnchor, state.FeedbackHasEnginePoint, coronaOffset, footprint,
				feedbackStrength, level: LogLevel.DEBUG);
	}

	// The tyre line is read as a world-space height, so re-resolving it every
	// tick keeps the corona sheet on the current underside as the vehicle
	// pitches and rolls (a tilted vehicle carries it slightly low), and a
	// vehicle whose physics was not up at entry drops onto its colliders one
	// tick later.
	protected void UpdateVehicleFeedback(RV_RuleVehicleEffectsState state, float strength)
	{
		if (!state || !state.FeedbackAnchor || state.FeedbackAnchor.IsDeleted() || !state.FeedbackComponent)
			return;

		vector localAnchor = state.LastFeedbackLocalAnchor;
		vector coronaOffset = state.LastFeedbackCoronaOffset;
		if (state.m_Vehicle && !state.m_Vehicle.IsDeleted())
			ResolveFeedbackPose(state, localAnchor, coronaOffset);

		float anchorMove = vector.Distance(localAnchor, state.LastFeedbackLocalAnchor);
		float offsetMove = vector.Distance(coronaOffset, state.LastFeedbackCoronaOffset);
		bool anchorMoved = anchorMove > RV_VEHICLE_EFFECTS_ANCHOR_MOVE_EPSILON
			|| offsetMove > RV_VEHICLE_EFFECTS_ANCHOR_MOVE_EPSILON;
		float feedbackStrength = ResolveFeedbackPresentationStrength(strength);
		float strengthStep = Math.AbsFloat(feedbackStrength - state.LastFeedbackStrength);
		bool strengthChanged = strengthStep > RV_VEHICLE_EFFECTS_DPS_EPSILON;
		if (!anchorMoved && !strengthChanged)
			return;

		state.LastFeedbackStrength = feedbackStrength;
		state.LastFeedbackLocalAnchor = localAnchor;
		state.LastFeedbackCoronaOffset = coronaOffset;
		PushFeedbackState(state);
	}

	// With an Engine sound point the anchor sits on the engine and the corona
	// sheet hangs below it on the tyre line; without one the anchor is the tyre
	// line and the sheet sits on it.
	protected void ResolveFeedbackPose(RV_RuleVehicleEffectsState state, out vector localAnchor, out vector coronaOffset)
	{
		vector boundsMinimum;
		vector boundsMaximum;
		state.m_Vehicle.GetBounds(boundsMinimum, boundsMaximum);
		vector undersidePoint = ResolveFeedbackLocalAnchor(state.m_Vehicle, boundsMinimum, boundsMaximum,
			m_Settings.m_vVehicleFeedbackLocalOffset);
		if (state.FeedbackHasEnginePoint)
		{
			localAnchor = state.FeedbackEnginePoint;
			coronaOffset = undersidePoint - localAnchor;
			return;
		}

		localAnchor = undersidePoint;
		coronaOffset = vector.Zero;
	}

	protected void PushFeedbackState(RV_RuleVehicleEffectsState state)
	{
		state.FeedbackComponent.SetPresentationState(state.LastFeedbackStrength,
			m_Settings.m_rVehicleFeedbackCoronaParticle, m_Settings.m_rVehicleFeedbackEngineParticle,
			state.FeedbackFootprint, state.LastFeedbackCoronaOffset, state.LastFeedbackLocalAnchor,
			m_Settings.m_fVehicleFeedbackMaximumRandomBirthRate, m_Settings.m_sVehicleFeedbackSoundEventPrefix,
			m_Settings.m_fVehicleFeedbackSoundVolume);
	}

	protected void DestroyVehicleFeedback(RV_RuleVehicleEffectsState state)
	{
		if (!state)
			return;

		IEntity feedbackAnchor = state.FeedbackAnchor;
		state.FeedbackAnchor = null;
		state.FeedbackComponent = null;
		state.LastFeedbackStrength = -1;
		if (!feedbackAnchor || feedbackAnchor.IsDeleted())
			return;

		SCR_EntityHelper.DeleteEntityAndChildren(feedbackAnchor);
	}

	protected bool EnsureFeedbackResource()
	{
		if (m_FeedbackResource && m_FeedbackResource.IsValid())
			return true;

		if (m_Settings.m_rVehicleFeedbackPrefab != "")
			m_FeedbackResource = Resource.Load(m_Settings.m_rVehicleFeedbackPrefab);
		if (m_FeedbackResource && m_FeedbackResource.IsValid())
		{
			m_bFeedbackResourceFailureLogged = false;
			return true;
		}

		if (!m_bFeedbackResourceFailureLogged)
		{
			m_bFeedbackResourceFailureLogged = true;
			PrintFormat("RV_VEHICLE_EFFECTS event=feedback_resource_unavailable prefab=%1",
				m_Settings.m_rVehicleFeedbackPrefab, level: LogLevel.ERROR);
		}
		return false;
	}

	protected void StepVehicles(float timeSlice)
	{
		if (!m_bRunning || timeSlice <= 0) return;
		if (Replication.IsClient())
		{
			PlayerController controller = GetGame().GetPlayerController();
			IEntity local;
			if (controller && controller.GetControlledEntity())
				local = CompartmentAccessComponent.GetVehicleIn(controller.GetControlledEntity());
			// The seat can empty several steps before ownership transfers.
			if (!local && !m_aCandidates.IsEmpty()) local = m_aCandidates[0];
			RplComponent replication;
			if (local && !local.IsDeleted()) replication = RplComponent.Cast(local.FindComponent(RplComponent));
			if (!replication || !replication.IsOwnerProxy()) local = null;
			if (!m_aCandidates.IsEmpty() && (!local || local != m_aCandidates[0]))
			{
				m_aCandidates.Clear();
				ClearAllVehicleStates("ownership_changed");
			}
			if (local && m_aCandidates.IsEmpty()) m_aCandidates.Insert(local);
		}

		RV_BoundaryQuery query;
		if (m_aCandidates.IsEmpty() || !RV_BoundaryRuntime.AcquireBoundaryQueryForProvider(m_Owner, m_PlayZone, query)) return;
		foreach (IEntity vehicle : m_aCandidates)
		{
			if (!vehicle || vehicle.IsDeleted()) continue;
			Physics physics = vehicle.GetPhysics();
			if (!physics || !physics.IsDynamic() || physics.IsKinematic() || physics.GetSimulationState() != SimulationState.SIMULATION) continue;
			vector pose[4];
			physics.GetWorldTransform(pose);
			if (!query.SamplePositionInto(pose[3], m_Sample)) continue;
			float linear = ResolveStrength(m_Sample.GetOuterBoundsPercentage(), m_Settings.m_fVehicleEffectsStartPercentage,
				m_Settings.m_fVehicleEffectsEndPercentage);
			RV_RuleVehicleEffectsState state;
			if (linear <= 0)
			{
				if (Replication.IsClient()) ClearVehicleState(vehicle, "zone_reentered");
				else
				{
					state = m_mVehicleStates.Get(vehicle);
					if (state) state.ResetImpairment();
				}
				continue;
			}

			state = TrackVehicle(vehicle);
			if (!state) continue;
			BaseVehicleControllerComponent controls = BaseVehicleControllerComponent.Cast(vehicle.FindComponent(BaseVehicleControllerComponent));
			IEntity driver;
			if (controls && controls.GetPilotCompartmentSlot()) driver = controls.GetPilotCompartmentSlot().GetOccupant();
			if (state.Driver != driver)
			{
				state.ResetImpairment();
				state.Driver = driver;
			}
			if (m_Settings.m_fVehicleImpairmentInboundScale != 1)
				ResolveDirection(state, query.GetShape(), pose[3]);
			ApplyImpairment(physics, state, ShapeStrength(linear, m_Settings.m_fVehicleEffectsStrengthExponent), timeSlice);
		}
	}

	protected void ApplyImpairment(Physics physics, RV_RuleVehicleEffectsState state, float strength, float timeSlice)
	{
		float mass = physics.GetMass();
		if (mass <= 0)
			return;

		vector velocity = physics.GetVelocity();
		vector horizontal = Vector(velocity[0], 0, velocity[2]);
		float horizontalSpeed = horizontal.Length();
		float directionScale = AdvanceDirectionScale(state, horizontal, horizontalSpeed, timeSlice);
		float drag = m_Settings.m_fVehicleImpairmentDragCoefficient * strength * directionScale;

		vector impulse = vector.Zero;
		float applied;

		if (horizontalSpeed > RV_VEHICLE_EFFECTS_MINIMUM_SPEED)
		{
			float horizontalCeiling = m_Settings.m_fVehicleImpairmentMaximumDeceleration * strength * directionScale;
			float horizontalDeceleration = ResolveAxisDeceleration(drag, horizontalCeiling, horizontalSpeed, timeSlice);
			if (horizontalDeceleration > 0)
			{
				impulse = horizontal * (-horizontalDeceleration / horizontalSpeed);
				applied = horizontalDeceleration;
			}
		}

		float climb = velocity[1];
		float filterAlpha = Math.Min(timeSlice / RV_VEHICLE_EFFECTS_CLIMB_FILTER_SECONDS, 1);
		state.ClimbFiltered = state.ClimbFiltered + (Math.Max(climb, 0) - state.ClimbFiltered) * filterAlpha;

		// Descent is never opposed, and the gate is the INSTANTANEOUS climb so
		// filter lag can never push an already-descending vehicle further down.
		if (m_Settings.m_bVehicleImpairmentResistClimb && climb > RV_VEHICLE_EFFECTS_MINIMUM_SPEED)
		{
			float climbCeiling = m_Settings.m_fVehicleImpairmentMaximumClimbDeceleration * strength * directionScale;
			float climbDeceleration = ResolveAxisDeceleration(drag, climbCeiling, state.ClimbFiltered, timeSlice);
			// The filtered value drives the force, the real one bounds it, so
			// the step can never carry the vehicle past zero climb.
			climbDeceleration = Math.Min(climbDeceleration, climb / timeSlice);
			if (climbDeceleration > 0)
			{
				impulse[1] = impulse[1] - climbDeceleration;
				applied = Math.Max(applied, climbDeceleration);
			}
		}

		state.LastAppliedDeceleration = applied;
		if (applied <= 0)
			return;

		physics.ApplyImpulse(impulse * (mass * timeSlice));
	}

	// Moves the direction scale toward its target at a bounded rate. The
	// exterior gradient is discontinuous across the medial axis outside a
	// concave vertex.
	protected float AdvanceDirectionScale(RV_RuleVehicleEffectsState state, vector horizontal, float horizontalSpeed,
		float timeSlice)
	{
		float target = 1;
		if (state.HasOutward && horizontalSpeed > RV_VEHICLE_EFFECTS_MINIMUM_SPEED)
		{
			float alignment = vector.Dot(horizontal * (1 / horizontalSpeed), state.Outward);
			target = ResolveDirectionScale(alignment, m_Settings.m_fVehicleImpairmentInboundScale);
		}

		float maximumStep = RV_VEHICLE_EFFECTS_DIRECTION_SLEW_PER_SECOND * timeSlice;
		state.DirectionScale = state.DirectionScale
			+ Math.Clamp(target - state.DirectionScale, -maximumStep, maximumStep);
		return Math.Max(state.DirectionScale, 0);
	}

	protected void LogStrengthStep(RV_RuleVehicleEffectsState state, float outsideDistance, float percentage,
		float appliedDPS, int snapshotSerial)
	{
		if (!m_bDebugLogging || !state)
			return;

		bool reachedMaximum = state.Strength >= 1 && state.LastLoggedStrength < 1;
		float step = Math.Floor(state.Strength / RV_VEHICLE_EFFECTS_LOG_STRENGTH_STEP)
			* RV_VEHICLE_EFFECTS_LOG_STRENGTH_STEP;
		if (step == state.LastLoggedStrength && !reachedMaximum)
			return;

		state.LastLoggedStrength = step;
		PrintFormat("RV_VEHICLE_EFFECTS event=strength vehicle=%1 strength=%2 outsideMetres=%3 percentage=%4 deceleration=%5 directionScale=%6 climbFiltered=%7 appliedDps=%8 snapshot=%9",
			state.VehicleID, state.Strength, outsideDistance, percentage, state.LastAppliedDeceleration,
			state.DirectionScale, state.ClimbFiltered, appliedDPS, snapshotSerial, level: LogLevel.DEBUG);
	}

	protected void ClearVehicleState(IEntity vehicle, string reason)
	{
		RV_RuleVehicleEffectsState state = m_mVehicleStates.Get(vehicle);
		if (!state)
			return;

		m_mVehicleStates.Remove(vehicle);
		if (s_mVehicleOwners.Get(vehicle) == this)
			s_mVehicleOwners.Remove(vehicle);
		ReleaseVehicleState(state, reason);
	}

	// A deleted vehicle's key reads back as null, so Get and Remove by key miss
	// it; remove by index.
	protected void PruneDeletedVehicleStates()
	{
		for (int index = m_mVehicleStates.Count() - 1; index >= 0; index--)
		{
			IEntity vehicle = m_mVehicleStates.GetKey(index);
			if (vehicle && !vehicle.IsDeleted())
				continue;

			RV_RuleVehicleEffectsState state = m_mVehicleStates.GetElement(index);
			m_mVehicleStates.RemoveElement(index);
			if (state)
				ReleaseVehicleState(state, "vehicle_deleted");
		}

		for (int ownerIndex = s_mVehicleOwners.Count() - 1; ownerIndex >= 0; ownerIndex--)
		{
			IEntity ownedVehicle = s_mVehicleOwners.GetKey(ownerIndex);
			if ((!ownedVehicle || ownedVehicle.IsDeleted()) && s_mVehicleOwners.GetElement(ownerIndex) == this)
				s_mVehicleOwners.RemoveElement(ownerIndex);
		}
	}

	protected void ReleaseVehicleState(notnull RV_RuleVehicleEffectsState state, string reason)
	{
		DestroyVehicleFeedback(state);
		ReleaseDamageContract(state);
		if (m_bDebugLogging && state.LastLoggedStrength >= 0)
			PrintFormat("RV_VEHICLE_EFFECTS event=cleared vehicle=%1 reason=%2", state.VehicleID, reason, level: LogLevel.DEBUG);
	}

	protected void ClearAllVehicleStates(string reason)
	{
		PruneDeletedVehicleStates();
		array<IEntity> tracked = {};
		foreach (IEntity vehicle, RV_RuleVehicleEffectsState state : m_mVehicleStates)
			tracked.Insert(vehicle);

		foreach (IEntity vehicle : tracked)
			ClearVehicleState(vehicle, reason);

		m_mVehicleStates.Clear();
	}

	// Below one the effect arrives earlier and then flattens; above one it is
	// delayed. Exactly one is the identity.
	static float ShapeStrength(float strength, float exponent)
	{
		float clamped = Math.Clamp(strength, 0, 1);
		if (clamped <= 0)
			return 0;

		float shapedExponent = Math.Max(exponent, RV_VEHICLE_EFFECTS_MIN_EXPONENT);
		if (shapedExponent == 1)
			return clamped;

		return Math.Clamp(Math.Pow(clamped, shapedExponent), 0, 1);
	}

	// Alignment is the dot of the direction of travel with the outward normal:
	// heading out keeps full strength so pushing deeper stays hard, heading back
	// in is scaled down so returning stays possible. Clamped at zero because a
	// negative scale would flip the impulse into thrust.
	static float ResolveDirectionScale(float alignment, float inboundScale)
	{
		float blend = Math.Clamp(alignment * 0.5 + 0.5, 0, 1);
		float inbound = Math.Max(inboundScale, 0);
		return Math.Max(inbound + (1 - inbound) * blend, 0);
	}

	// The ceiling arrives scaled by strength, so half strength can never
	// decelerate harder than half the maximum. The final clamp never removes
	// more speed than the axis has.
	static float ResolveAxisDeceleration(float gain, float ceiling, float speed, float timeSlice)
	{
		if (speed <= 0 || timeSlice <= 0)
			return 0;

		float requested = Math.Max(gain, 0) * speed;
		float limited = Math.Min(requested, Math.Max(ceiling, 0));
		return Math.Min(limited, speed / timeSlice);
	}

	static float ResolveZoneDPS(float maximumHealth, float maximumFractionPerSecond, float strength)
	{
		return Math.Max(maximumHealth, 0) * Math.Clamp(maximumFractionPerSecond, 0, 1) * Math.Clamp(strength, 0, 1);
	}

	static float ResolveAppliedDPS(float zoneDPS, float baselineDPS)
	{
		return Math.Max(Math.Max(zoneDPS, 0), Math.Max(baselineDPS, 0));
	}

	static float ResolveFeedbackPresentationStrength(float strength)
	{
		float clampedStrength = Math.Clamp(strength, 0, 1);
		if (clampedStrength <= 0)
			return 0;

		int stage = Math.Clamp(Math.Ceil(clampedStrength * RV_VEHICLE_EFFECTS_FEEDBACK_STAGES), 1,
			RV_VEHICLE_EFFECTS_FEEDBACK_STAGES);
		return stage * (1.0 / RV_VEHICLE_EFFECTS_FEEDBACK_STAGES);
	}

	// The underside point: the centre of the bounds horizontally and the
	// collider bottom vertically. Reforger vehicle origins sit on the
	// ground-contact plane, and the colliders reach the tyres and skids where
	// the chassis bounds stop short (14 cm on the M151A2). Falls back to 85% of
	// bounds height while physics is not up, the first frames after a spawn.
	static vector ResolveFeedbackLocalAnchor(IEntity vehicle, vector boundsMinimum, vector boundsMaximum,
		vector localOffset)
	{
		vector dimensions = boundsMaximum - boundsMinimum;
		if (dimensions[0] <= RV_VEHICLE_EFFECTS_BOUNDS_EPSILON || dimensions[1] <= RV_VEHICLE_EFFECTS_BOUNDS_EPSILON
			|| dimensions[2] <= RV_VEHICLE_EFFECTS_BOUNDS_EPSILON)
		{
			return localOffset;
		}

		float height = Math.Lerp(boundsMinimum[1], boundsMaximum[1], 0.85);
		float colliderBottom;
		if (vehicle && ResolveColliderBottom(vehicle, colliderBottom))
			height = colliderBottom;

		float centreX = (boundsMinimum[0] + boundsMaximum[0]) * 0.5;
		float centreZ = (boundsMinimum[2] + boundsMaximum[2]) * 0.5;
		return Vector(centreX, height, centreZ) + localOffset;
	}

	// The vehicle's authored Engine sound point, in its own frame. Script has no
	// getter for it, so it is read from the prefab's vehicle sound component.
	static bool ResolveEngineSoundPoint(notnull IEntity vehicle, out vector point)
	{
		EntityPrefabData prefabData = vehicle.GetPrefabData();
		if (!prefabData)
			return false;

		BaseContainer prefab = prefabData.GetPrefab();
		if (!prefab)
			return false;

		IEntitySource entitySource = prefab.ToEntitySource();
		if (!entitySource)
			return false;

		IEntityComponentSource soundSource =
			SCR_BaseContainerTools.FindComponentSource(entitySource, VehicleSoundComponent);
		if (!soundSource)
			return false;

		BaseContainerList soundPoints = soundSource.GetObjectArray("SoundPoints");
		if (!soundPoints)
			return false;

		for (int i = 0, count = soundPoints.Count(); i < count; i++)
		{
			BaseContainer soundPoint = soundPoints.Get(i);
			if (!soundPoint || soundPoint.GetName() != "Engine")
				continue;

			vector offset;
			if (!soundPoint.Get("Offset", offset))
				return false;

			point = offset;
			return true;
		}

		return false;
	}

	// Zero plays the corona at its authored size.
	static vector ResolveFeedbackFootprint(vector boundsMinimum, vector boundsMaximum)
	{
		vector dimensions;
		vector centre;
		if (!RV_VehicleDamageFeedbackComponent.ResolveCoronaBox(boundsMinimum, boundsMaximum, dimensions, centre))
			return vector.Zero;

		return dimensions;
	}

	// The lowest point of the collision geometry, in the vehicle's own frame.
	// Enfusion exposes collider bounds in world or physics space, never entity
	// space: GetGeomDirectBounds is physics space, and pairing it with
	// GetGeomTransform mixes frames. The world box minus the vehicle's height is
	// exact only while level; pitched or rolled the figure comes out low.
	// Returns false while physics is not up yet.
	static bool ResolveColliderBottom(notnull IEntity vehicle, out float bottom)
	{
		Physics physics = vehicle.GetPhysics();
		if (!physics)
			return false;

		int geoms = physics.GetNumGeoms();
		if (geoms <= 0)
			return false;

		bool found;
		float lowest;
		for (int i = 0; i < geoms; i++)
		{
			vector geomMinimum;
			vector geomMaximum;
			physics.GetGeomWorldBounds(i, geomMinimum, geomMaximum);
			if (!found || geomMinimum[1] < lowest)
			{
				lowest = geomMinimum[1];
				found = true;
			}
		}

		if (!found)
			return false;

		bottom = lowest - vehicle.GetOrigin()[1];
		return true;
	}
}
