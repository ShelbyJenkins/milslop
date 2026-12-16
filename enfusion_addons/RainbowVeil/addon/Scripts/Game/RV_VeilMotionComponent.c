// Runs the active zone's straight-wall movement. Each machine moves its own
// wall through RV_PlayZoneComponent.SetZoneShape: a straight zone's own, or a
// path zone's moving wall in its linked play zone. Route heights replicate
// on join, then only the schedule and progress.
// Collider-free walls evaluate the shared clock and publish every frame;
// presentation has its own cadence. Movement waits for TriggerStraightWallMovement.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Runtime", description: "Drives the active zone's straight-wall movement. Place beside RV_PlayZoneComponent on the game mode.")]
class RV_VeilMotionComponentClass : SCR_BaseGameModeComponentClass
{
}

class RV_VeilMotionComponent : SCR_BaseGameModeComponent
{
	// The schedule start on the server clock every machine shares. Running
	// is replicated separately because a timestamp has no empty value.
	[RplProp(onRplName: "OnScheduleReplicated")]
	protected bool m_bReplicatedRunning;

	[RplProp(onRplName: "OnScheduleReplicated")]
	protected WorldTimestamp m_ReplicatedStartTimestamp;

	[RplProp(onRplName: "OnScheduleReplicated")]
	protected string m_sReplicatedZoneId;

	// Native blocking walls replicate actual bounded progress, so a server hitch
	// cannot make peers infer an unsafe catch-up jump from the start clock.
	[RplProp()]
	protected float m_fReplicatedTravelDistance;
	protected string m_sTriggeredZoneId;
	protected float m_fTravelDistance;
	protected ref RV_StraightWallSchedule m_TravelSchedule;
	protected float m_fLastTravelElapsed;
	protected float m_fProxyElapsed;
	protected bool m_bTravelComplete;
	protected bool m_bFrameMotion;
	protected int m_iVisualFramesUntilUpdate;
	protected bool m_bVisualUpdateDue;
	protected int m_iEffectsFramesUntilUpdate;
	protected bool m_bEffectsUpdateDue;

	protected IEntity m_Owner;
	protected bool m_bIsProxy;
	protected RV_PlayZoneComponent m_PlayZone;
	protected bool m_bPublishing;
	protected bool m_bRunning;
	protected string m_sRunningZoneId;
	protected WorldTimestamp m_StartTimestamp;
	protected float m_fLastPhase = -1;
	protected int m_iStepIntervalMs;
	protected ref RV_CompiledVeilDescriptor m_Descriptor;
	protected ref RV_ZoneStraightWall m_StraightSource = new RV_ZoneStraightWall();
	protected ref RV_ZoneShape m_RestoreShape;
	protected string m_sRestoreZoneId;
	protected bool m_bRestoreLinkedWall;
	float GetStraightWallTravelDistance() { return m_fTravelDistance; }
	bool IsStraightWallTravelComplete() { return m_bTravelComplete; }
	float GetStraightWallSpeed()
	{
		if (!m_bRunning || m_bTravelComplete || !m_TravelSchedule || m_fTravelDistance <= 0) return 0;
		return m_TravelSchedule.GetSpeedAtTime(m_TravelSchedule.GetTimeAtDistance(m_fTravelDistance));
	}

	// Soft walls publish their position from this same schedule on both peers.
	bool GetTravelSinceShove(WorldTimestamp at, out vector travel)
	{
		if (!m_bRunning || !m_bFrameMotion || !m_TravelSchedule) return false;
		float elapsed = at.DiffSeconds(m_StartTimestamp) - m_Descriptor.m_Motion.m_fStartDelaySeconds;
		if (elapsed <= 0 || elapsed >= m_TravelSchedule.m_fDuration || m_TravelSchedule.GetSpeedAtTime(elapsed) <= 0) return false;
		float fraction = (m_fTravelDistance - m_TravelSchedule.GetDistanceAtTime(elapsed)) / m_TravelSchedule.m_fLength;
		travel = m_Descriptor.GetTravelOffset() * fraction;
		return true;
	}

	// Authority's actual remaining travel, including the start delay. Consumers
	// must not infer completion from nominal duration when a frame bounds a step.
	float GetStraightWallRemainingSeconds()
	{
		if (!m_bRunning || !m_TravelSchedule)
			return 0;
		float delay = Math.Max(0, m_Descriptor.m_Motion.m_fStartDelaySeconds - GetServerTimestamp().DiffSeconds(m_StartTimestamp));
		return delay + Math.Max(0, m_TravelSchedule.m_fDuration - m_TravelSchedule.GetTimeAtDistance(m_fTravelDistance));
	}

	// Preflight uses the effective configuration, including host overrides.
	// Returns peak speed in m/s and traversal duration in seconds, excluding the start delay.
	bool CheckStraightWallMovement(out float speedMetresPerSecond, out float durationSeconds, out string failure)
	{
		Bind();
		if (!m_PlayZone || !m_PlayZone.IsReady())
		{
			failure = "straight_wall_not_ready";
			return false;
		}
		RV_CompiledVeilDescriptor descriptor = GetMotionVeil();
		if (!descriptor)
		{
			failure = "straight_wall_has_no_movement_path";
			return false;
		}
		RV_StraightWallSchedule schedule;
		bool frameMotion;
		if (!ResolveParameters(descriptor, schedule, frameMotion, failure))
			return false;
		speedMetresPerSecond = schedule.GetPeakSpeed();
		durationSeconds = schedule.m_fDuration;
		return true;
	}

	// Authority-only, idempotent until zone selection/availability resets the
	// wall. Call once at the application's chosen moment; RV owns the delay.
	// False when the wall cannot start. A zone without a Movement Path has
	// nothing to start.
	bool TriggerStraightWallMovement()
	{
		if (!Replication.IsServer() || m_bIsProxy)
			return false;
		Bind();
		if (m_PlayZone && m_PlayZone.IsReady() && !GetMotionVeil())
			return true;
		float speedMetresPerSecond, durationSeconds;
		string failure;
		if (!CheckStraightWallMovement(speedMetresPerSecond, durationSeconds, failure))
		{
			PrintFormat("RV_VEIL_MOTION event=trigger_rejected reason=%1", failure, level: LogLevel.WARNING);
			return false;
		}
		string zoneId = m_PlayZone.GetActiveZoneId();
		if (m_bRunning && m_sRunningZoneId == zoneId)
			return true;
		m_sTriggeredZoneId = zoneId;
		Start(zoneId);
		return m_bRunning;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Owner = owner;
		RplComponent replication = RplComponent.Cast(
			owner.FindComponent(RplComponent)
		);
		m_bIsProxy = replication && replication.IsProxy();
	}

	override bool RplSave(ScriptBitWriter writer)
	{
		RV_CurtainLayoutResolver.WriteTravelHeights(writer, GetOwner().GetWorld());
		return true;
	}

	override bool RplLoad(ScriptBitReader reader)
	{
		return RV_CurtainLayoutResolver.ReadTravelHeights(reader, GetOwner().GetWorld());
	}

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		Bind();
		Evaluate();
	}

	override void OnGameEnd()
	{
		Stop(false);
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		Stop(false);
		if (GetGame())
			GetGame().GetCallqueue().Remove(RestoreAuthoredVeil);
		Unbind();
		m_Owner = null;
		super.OnDelete(owner);
	}

	bool IsRunning()
	{
		return m_bRunning;
	}

	// A step of the running schedule. The authored-veil restore also publishes,
	// but only after Stop has ended the run.
	bool IsPublishingMotion()
	{
		return m_bPublishing && m_bRunning && m_Descriptor != null;
	}

	// For snapshot subscribers: true while the provider's motion component is
	// publishing a step, so the revision moves the same wall rather than
	// replacing it and must not restart rules or force membership lanes due.
	static bool IsMotionPublication(RV_PlayZoneComponent provider)
	{
		RV_VeilMotionComponent motion = ForProvider(provider);
		return motion && motion.IsPublishingMotion();
	}

	static bool ShouldUpdateStraightWallVisuals(RV_PlayZoneComponent provider)
	{
		RV_VeilMotionComponent motion = ForProvider(provider);
		return !motion || !motion.IsPublishingMotion() || !motion.m_bFrameMotion
			|| motion.m_bTravelComplete || motion.m_bVisualUpdateDue;
	}

	static bool ShouldUpdateStraightWallEffects(RV_PlayZoneComponent provider)
	{
		RV_VeilMotionComponent motion = ForProvider(provider);
		return !motion || !motion.IsPublishingMotion() || !motion.m_bFrameMotion
			|| motion.m_bTravelComplete || motion.m_bEffectsUpdateDue;
	}

	// The motion that moves this provider's zone: its own game mode's, or for a
	// path zone's linked wall, the motion of the path zone that moves it.
	static RV_VeilMotionComponent ForProvider(RV_PlayZoneComponent provider)
	{
		if (!provider || !provider.GetOwner())
			return null;
		RV_VeilMotionComponent motion = RV_VeilMotionComponent.Cast(provider.GetOwner().FindComponent(RV_VeilMotionComponent));
		if (motion)
			return motion;
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Find();
		if (!runtime || runtime.GetLinkedWallPlayZone() != provider)
			return null;
		return RV_VeilMotionComponent.Cast(runtime.GetOwner().FindComponent(RV_VeilMotionComponent));
	}

	// The straight wall whose Movement Path runs: the active zone's own, or the
	// one moving inside it. Null when the zone has no Movement Path.
	protected RV_CompiledVeilDescriptor GetMotionVeil()
	{
		RV_CompiledVeilDescriptor veil = m_PlayZone.GetActiveVeilDescriptor();
		if (veil)
			veil = veil.GetStraightWallVeil();
		if (veil && veil.HasMotion())
			return veil;
		return null;
	}

	// A linked play zone that starts while its wall is under way catches up here.
	void PublishLinkedWall()
	{
		if (m_bRunning && m_Descriptor && m_Descriptor.m_bInsideZone && m_fLastPhase >= 0)
			Publish(m_fLastPhase);
	}

	// The zone's shape stays as authored; its moving wall has its own play zone.
	protected RV_PlayZoneComponent GetLinkedWallPlayZone()
	{
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(m_Owner.FindComponent(RV_RuntimeComponent));
		if (runtime)
			return runtime.GetLinkedWallPlayZone();
		return null;
	}

	protected void Bind()
	{
		if (m_PlayZone || !m_Owner)
			return;
		m_PlayZone = RV_PlayZoneComponent.Cast(m_Owner.FindComponent(RV_PlayZoneComponent));
		if (!m_PlayZone)
		{
			Print("RV_VEIL_MOTION event=bind_failed reason=missing_play_zone", LogLevel.ERROR);
			return;
		}
		m_PlayZone.GetOnSnapshotChanged().Insert(OnPlayZoneChanged);
	}

	protected void Unbind()
	{
		if (m_PlayZone)
			m_PlayZone.GetOnSnapshotChanged().Remove(OnPlayZoneChanged);
		m_PlayZone = null;
	}

	protected void OnPlayZoneChanged(
		RV_PlayZoneComponent provider,
		RV_ZoneShape snapshot,
		int snapshotSerial,
		RV_EPlayZoneStatus status)
	{
		if (m_bPublishing || provider != m_PlayZone)
			return;
		Evaluate();
	}

	// Decides from the provider's current state whether motion should run.
	// A zone change restarts; unavailability stops and restores the authored
	// veil so the next match starts from the authored shape.
	protected void Evaluate()
	{
		if (!m_PlayZone)
			return;

		string zoneId = m_PlayZone.GetActiveZoneId();
		if (!m_PlayZone.IsReady() || zoneId.IsEmpty())
		{
			if (m_bRunning)
				Stop(true);
			return;
		}
		if (m_bRunning)
		{
			if (zoneId == m_sRunningZoneId)
			{
				if (GetMotionVeil() != m_Descriptor)
				{
					Stop(true);
					// A rebuilt veil, such as a late Corner Roundness override,
					// rejoins the authority's schedule while it still runs this zone.
					if (m_bIsProxy)
						Start(zoneId);
				}
				else
					RefreshParameters();
				return;
			}
			Stop(false);
		}
		Start(zoneId);
	}

	protected void Start(string zoneId)
	{
		RV_CompiledVeilDescriptor descriptor = GetMotionVeil();
		if (!descriptor)
			return;
		if (!m_bIsProxy && m_sTriggeredZoneId != zoneId)
			return;

		if (descriptor.m_bInsideZone)
			descriptor.ConfigureStraightShape(m_StraightSource);
		m_Descriptor = descriptor;
		m_sRunningZoneId = zoneId;
		RefreshParameters();
		if (!m_TravelSchedule)
		{
			m_Descriptor = null;
			m_sRunningZoneId = "";
			return;
		}

		if (m_bIsProxy)
		{
			if (!m_bReplicatedRunning || m_sReplicatedZoneId != zoneId)
			{
				m_Descriptor = null;
				m_sRunningZoneId = "";
				return;
			}
			m_StartTimestamp = m_ReplicatedStartTimestamp;
		}
		else
		{
			m_StartTimestamp = GetServerTimestamp();
			m_ReplicatedStartTimestamp = m_StartTimestamp;
			m_sReplicatedZoneId = zoneId;
			m_bReplicatedRunning = true;
			m_fReplicatedTravelDistance = 0;
			Replication.BumpMe();
		}

		// The first publication waits for the schedule to move off the authored
		// veil: publishing from inside the provider event would nest two commits.
		m_bRunning = true;
		m_fLastPhase = 0;
		m_fTravelDistance = 0;
		m_fProxyElapsed = 0;
		if (m_bIsProxy)
			m_fTravelDistance = m_fReplicatedTravelDistance;
		m_fLastTravelElapsed = Math.Max(0, GetServerTimestamp().DiffSeconds(m_StartTimestamp) - descriptor.m_Motion.m_fStartDelaySeconds);
		m_bTravelComplete = false;
		m_iStepIntervalMs = ResolveStepIntervalMs();
		ScheduleSteps();
	}

	protected bool ResolveParameters(notnull RV_CompiledVeilDescriptor descriptor, out RV_StraightWallSchedule schedule,
		out bool frameMotion, out string failure)
	{
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(m_Owner, m_PlayZone);
		return ResolveMotion(descriptor, configuration, schedule, frameMotion, failure);
	}

	// The motion a zone's configuration, with its selected settings override,
	// gives the veil. Startup validation runs the same rules for each matchup.
	static bool ResolveMotion(notnull RV_CompiledVeilDescriptor descriptor, RV_ZoneConfigurationComponent configuration,
		out RV_StraightWallSchedule schedule, out bool frameMotion, out string failure)
	{
		schedule = null;
		frameMotion = descriptor.m_bInsideZone || (configuration
			&& (!configuration.GetCurtainEnabled() || !configuration.GetOuterCurtainCollisionEnabled()
				|| configuration.GetOuterCurtainSettings().m_bSoftContactEnabled));
		if (!RV_StraightWallPath.ResolveSchedule(descriptor, descriptor.m_Motion, schedule, failure))
			return false;
		if (!frameMotion && schedule.GetPeakSpeed() > RV_StraightWallPath.MAX_COLLIDER_SPEED_MPS + 0.00001)
		{
			failure = "straight_wall_native_collider_requires_speed_at_most_4.5_mps:enable_soft_contact_for_faster_motion";
			return false;
		}
		return true;
	}

	// Startup validation under the configuration's selected settings: a
	// Movement Path must resolve. A veil without one passes.
	static bool ValidateMotion(RV_CompiledVeilDescriptor veil, RV_ZoneConfigurationComponent configuration, out string failure)
	{
		failure = "";
		RV_CompiledVeilDescriptor wall;
		if (veil)
			wall = veil.GetStraightWallVeil();
		if (!wall || !wall.HasMotion())
			return true;
		RV_StraightWallSchedule schedule;
		bool frameMotion;
		string reason;
		if (ResolveMotion(wall, configuration, schedule, frameMotion, reason))
			return true;
		failure = "wall_motion_rejected:" + reason;
		return false;
	}

	// Re-read on every settings change so a proxy that applies its override
	// late converges on the same stepping.
	protected void RefreshParameters()
	{
		if (!m_Descriptor)
			return;

		string parameterFailure;
		if (!ResolveParameters(m_Descriptor, m_TravelSchedule, m_bFrameMotion, parameterFailure))
		{
			PrintFormat("RV_VEIL_MOTION event=parameters_rejected zoneId=%1 reason=%2", m_sRunningZoneId, parameterFailure,
				level: LogLevel.ERROR);
			m_TravelSchedule = null;
		}
		if (!m_bRunning)
			return;

		if (!m_TravelSchedule)
		{
			Stop(true);
			return;
		}
		int stepMs = ResolveStepIntervalMs();
		if (stepMs != m_iStepIntervalMs)
		{
			m_iStepIntervalMs = stepMs;
			ScheduleSteps();
		}
	}

	protected void ScheduleSteps()
	{
		m_iVisualFramesUntilUpdate = 0;
		m_iEffectsFramesUntilUpdate = 0;
		GetGame().GetCallqueue().Remove(Step);
		GetGame().GetCallqueue().Remove(CatchUpStraightWall);
		ClearEventMask(m_Owner, EntityEvent.FRAME);
		if (m_bTravelComplete)
			return;
		if (m_bFrameMotion)
		{
			SetEventMask(m_Owner, EntityEvent.FRAME);
			m_Owner.SetFlags(EntityFlags.ACTIVE);
		}
		else
			GetGame().GetCallqueue().CallLater(Step, m_iStepIntervalMs, true);
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFrameMotion && m_bRunning && !m_bTravelComplete)
		{
			m_iVisualFramesUntilUpdate--;
			m_bVisualUpdateDue = m_iVisualFramesUntilUpdate <= 0;
			if (m_bVisualUpdateDue)
				m_iVisualFramesUntilUpdate = Math.ClampInt(m_Descriptor.m_Motion.m_eVisualCadence, 1, 4);
			m_iEffectsFramesUntilUpdate--;
			m_bEffectsUpdateDue = m_iEffectsFramesUntilUpdate <= 0;
			if (m_bEffectsUpdateDue)
				m_iEffectsFramesUntilUpdate = Math.ClampInt(m_Descriptor.m_Motion.m_eEffectsCadence, 1, 4);
			Step();
		}
	}

	protected int ResolveStepIntervalMs()
	{
		if (m_bFrameMotion)
			return 0;
		return Math.Round(RV_StraightWallPath.STEP_SECONDS * 1000);
	}

	protected void Step()
	{
		if (!m_bRunning || !m_PlayZone || !m_Descriptor || !m_TravelSchedule)
			return;

		float elapsed = GetServerTimestamp().DiffSeconds(m_StartTimestamp);
		if (m_bFrameMotion && m_bIsProxy)
		{
			// A server timestamp can repeat across several frames. Advance
			// between samples, keeping the lead within one physics step.
			m_fProxyElapsed = Math.Clamp(m_fProxyElapsed + m_Owner.GetWorld().GetTimeSlice(),
				elapsed, elapsed + PhysicsWorld.GetTimeSlice(m_Owner));
			elapsed = m_fProxyElapsed;
		}
		AdvanceStraightWall(elapsed);
		float phase = m_fTravelDistance / m_TravelSchedule.m_fLength;
		if (m_fLastPhase >= 0 && phase == m_fLastPhase)
			return;

		m_fLastPhase = phase;
		if (!Publish(phase))
		{
			PrintFormat(
				"RV_VEIL_MOTION event=provider_rejected zoneId=%1 phase=%2",
				m_sRunningZoneId,
				phase,
				level: LogLevel.ERROR
			);
			Stop(false);
		}
	}

	protected void AdvanceStraightWall(float elapsedSeconds)
	{
		float travelElapsed = Math.Max(0, elapsedSeconds - m_Descriptor.m_Motion.m_fStartDelaySeconds);
		float deltaSeconds = Math.Max(0, travelElapsed - m_fLastTravelElapsed);
		m_fLastTravelElapsed = travelElapsed;
		float length = m_TravelSchedule.m_fLength;
		if (m_bFrameMotion)
		{
			// All peers evaluate the same server clock. Visual movement does not
			// wait for progress packets or inherit the native collider step cap.
			m_fTravelDistance = m_TravelSchedule.GetDistanceAtTime(travelElapsed);
			if (m_fTravelDistance >= length)
			{
				m_bTravelComplete = true;
				ClearEventMask(m_Owner, EntityEvent.FRAME);
			}
			return;
		}
		float target = length;
		if (m_bIsProxy)
			target = Math.Clamp(m_fReplicatedTravelDistance, m_fTravelDistance, length);
		float motionTime = m_TravelSchedule.GetTimeAtDistance(m_fTravelDistance);
		float advance = Math.Clamp(m_TravelSchedule.GetDistanceAtTime(motionTime + deltaSeconds) - m_fTravelDistance, 0, RV_StraightWallPath.MAX_STEP_METRES);
		// A proxy held back by stale replicated progress catches up to the
		// schedule, within the step limit and never past the authority.
		float scheduled = m_TravelSchedule.GetDistanceAtTime(travelElapsed);
		if (m_bIsProxy)
			advance = Math.Min(Math.Max(advance, scheduled - m_fTravelDistance), RV_StraightWallPath.MAX_STEP_METRES);
		advance = Math.Min(advance, target - m_fTravelDistance);
		m_fTravelDistance += advance;
		// At top speed the authority moves the full step limit, so a lagging proxy
		// takes one extra step per frame until it reaches the schedule or the
		// authority's progress.
		if (m_bIsProxy && m_fTravelDistance + 0.001 < Math.Min(target, scheduled))
		{
			GetGame().GetCallqueue().Remove(CatchUpStraightWall);
			GetGame().GetCallqueue().CallLater(CatchUpStraightWall, 0, false);
		}
		if (!m_bIsProxy && advance > 0)
		{
			m_fReplicatedTravelDistance = m_fTravelDistance;
			Replication.BumpMe();
		}
		if (m_fTravelDistance >= length)
		{
			m_bTravelComplete = true;
			GetGame().GetCallqueue().Remove(Step);
		}
	}

	protected void CatchUpStraightWall()
	{
		Step();
	}

	// False when the provider rejects the moved wall. A path zone without its
	// linked play zone has nothing to move.
	protected bool Publish(float travelled)
	{
		m_Descriptor.ConfigureStraightShape(m_StraightSource, travelled);
		RV_PlayZoneComponent target = m_PlayZone;
		if (m_Descriptor.m_bInsideZone)
			target = GetLinkedWallPlayZone();
		if (!target)
			return true;
		m_bPublishing = true;
		target.SetZoneShape(m_StraightSource);
		m_bPublishing = false;
		return target.IsReady();
	}

	// Stopping usually happens inside a provider event, so the authored veil
	// is restored on the next frame rather than by nesting a second commit
	// inside the one being delivered.
	protected void Stop(bool restoreAuthoredVeil)
	{
		if (m_Owner)
			ClearEventMask(m_Owner, EntityEvent.FRAME);
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Step);
			GetGame().GetCallqueue().Remove(CatchUpStraightWall);
		}
		bool wasRunning = m_bRunning;
		m_bRunning = false;
		m_sTriggeredZoneId = "";
		m_bTravelComplete = false;
		if (!m_bIsProxy && m_bReplicatedRunning)
		{
			m_bReplicatedRunning = false;
			m_sReplicatedZoneId = "";
			Replication.BumpMe();
		}
		// A path zone's moving wall stands at its authored start again.
		if (wasRunning && m_Descriptor && m_Descriptor.m_bInsideZone && GetGame())
		{
			RV_ZoneStraightWall start = new RV_ZoneStraightWall();
			m_Descriptor.ConfigureStraightShape(start);
			m_RestoreShape = start;
			m_bRestoreLinkedWall = true;
			m_sRestoreZoneId = m_sRunningZoneId;
			GetGame().GetCallqueue().Remove(RestoreAuthoredVeil);
			GetGame().GetCallqueue().CallLater(RestoreAuthoredVeil, 0, false);
		}
		else if (wasRunning && restoreAuthoredVeil && m_Descriptor && GetGame())
		{
			string failure;
			if (RV_VeilShapeEvaluator.BuildStaticVeil(m_Descriptor, m_RestoreShape, failure))
			{
				m_bRestoreLinkedWall = false;
				m_sRestoreZoneId = m_sRunningZoneId;
				GetGame().GetCallqueue().Remove(RestoreAuthoredVeil);
				GetGame().GetCallqueue().CallLater(RestoreAuthoredVeil, 0, false);
			}
			else
			{
				PrintFormat("RV_VEIL_MOTION event=restore_failed zoneId=%1 reason=%2", m_sRunningZoneId, failure,
					level: LogLevel.ERROR);
			}
		}
		m_Descriptor = null;
		m_TravelSchedule = null;
		m_sRunningZoneId = "";
		m_fLastPhase = -1;
	}

	protected WorldTimestamp GetServerTimestamp()
	{
		ChimeraWorld world = m_Owner.GetWorld();
		return world.GetServerTimestamp();
	}

	protected void RestoreAuthoredVeil()
	{
		RV_PlayZoneComponent target = m_PlayZone;
		if (m_bRestoreLinkedWall)
			target = GetLinkedWallPlayZone();
		if (m_bRunning || !target || !m_RestoreShape
			|| target.GetActiveZoneId() != m_sRestoreZoneId)
		{
			m_RestoreShape = null;
			return;
		}
		m_bPublishing = true;
		target.SetZoneShape(m_RestoreShape);
		m_bPublishing = false;
		m_RestoreShape = null;
	}

	protected void OnScheduleReplicated()
	{
		if (!m_bIsProxy)
			return;
		if (m_bRunning)
		{
			if (!m_bReplicatedRunning
				|| m_sReplicatedZoneId != m_sRunningZoneId)
			{
				Stop(true);
				return;
			}
			if (!m_ReplicatedStartTimestamp.Equals(m_StartTimestamp))
			{
				m_StartTimestamp = m_ReplicatedStartTimestamp;
				m_fLastPhase = -1;
				Step();
			}
			return;
		}
		Evaluate();
	}
}
