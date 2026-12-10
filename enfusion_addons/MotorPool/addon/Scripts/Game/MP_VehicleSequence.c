enum MP_EVehicleSequenceState
{
	RUNNING,
	COMPLETED,
	CANCELLED,
	FAILED
}

// Each execution owns its clock, paths and actions; an authoring component can serve many vehicles.
class MP_VehicleSequence
{
	protected static ref array<MP_VehicleSequence> s_Runs = {};
	protected ref array<ref MP_VehicleSequenceRule> m_aRules = {};
	protected MP_EVehicleSequenceState m_eState;
	protected ref array<ref MP_VehicleSequenceAction> m_aActions = {};
	protected ref MP_EngineRule m_SpawnEngine;
	protected ref MP_VehicleNavigationDriver m_Navigation;
	protected IEntity m_Vehicle;
	protected MP_VehicleSequenceRule m_ActiveMovement;
	protected MP_PathRule m_FinalPath;
	protected float m_fSpawnTime;
	protected float m_fArrivalTime = -1;
	protected float m_fMovementAttempt;
	protected float m_fNextEngineAttempt;
	protected bool m_bMovementCancelled;
	protected bool m_bWrecked;
	protected bool m_bOwnedInput;
	protected bool m_bOwnsNavigation;
	protected bool m_bRestartEngine;
	protected bool m_bEngineRan;

	bool Initialize(MP_VehicleSequenceComponent source, IEntity vehicle, MP_PathRule routeOverride = null)
	{
		if (!vehicle || Replication.IsClient() || SCR_Global.IsEditMode()) return false;
		IEntity owner = source.GetOwner();
		m_Vehicle = vehicle;
		m_fSpawnTime = vehicle.GetWorld().GetWorldTime();
		m_Navigation = source.CreateNavigation(vehicle);
		m_bOwnsNavigation = source.OwnsNavigation();
		m_bRestartEngine = source.RestartsEngine();
		if (routeOverride) m_aRules.Insert(routeOverride);
		else source.BuildRules(m_aRules, vehicle);
		if (!routeOverride && source.StartsEngine())
		{
			m_SpawnEngine = new MP_EngineRule();
			m_SpawnEngine.m_bEngineRunning = true;
			m_aActions.Insert(m_SpawnEngine);
		}
		array<ref MP_VehicleSequenceRule> validRules = {};
		foreach (int index, MP_VehicleSequenceRule rule : m_aRules)
		{
			MP_RandomControlRule randomRule = MP_RandomControlRule.Cast(rule);
			if (randomRule)
			{
				rule = randomRule.CreateControlRule();
				m_aRules[index] = rule;
			}
			MP_ControlRule controls = MP_ControlRule.Cast(rule);
			MP_PathRule path = MP_PathRule.Cast(rule);
			if (!rule || rule.m_fStartTime < 0 || (controls && controls.m_fStopTime <= rule.m_fStartTime)
				|| (path && (path.m_fSpeed < 0 || (path.m_fStopTime != 0 && path.m_fStopTime <= rule.m_fStartTime))))
			{
				PrintFormat("MotorPool sequence: invalid timing or speed in rule %1", index + 1, level: LogLevel.ERROR);
				continue;
			}
			if ((controls || path) && !m_Navigation)
			{
				Print("MotorPool sequence: movement needs a navigation driver on the sequence or vehicle", LogLevel.ERROR);
				continue;
			}
			if (path)
			{
				string reason;
				if (!routeOverride) reason = path.ReadPath(owner, vehicle);
				if (!reason.IsEmpty())
				{
					PrintFormat("MotorPool sequence: route rule %1: %2", index + 1, reason, level: LogLevel.ERROR);
					return false;
				}
				m_FinalPath = path;
			}
			validRules.Insert(rule);
		}
		m_aRules = validRules;
		if (!routeOverride) source.BuildActions(m_aActions);
		foreach (MP_VehicleSequenceRule movementRule : m_aRules)
		{
			MP_PathRule routeRule = MP_PathRule.Cast(movementRule);
			if (!routeRule) continue;
			MP_VehicleRouteEntity route = MP_VehicleRouteEntity.Cast(owner);
			if (route && !routeOverride) route.CollectActions(routeRule.m_Path, m_aActions);
			break;
		}
		for (int index = m_aActions.Count() - 1; index >= 0; index--)
		{
			MP_VehicleSequenceAction action = m_aActions[index];
			if (!action || action.m_fStartTime < 0 || (action.m_bOnArrival && (!m_FinalPath || !m_FinalPath.m_bStopAtEnd)))
			{
				Print("MotorPool sequence: arrival events need navigation with Stop At End; event times must be nonnegative", LogLevel.ERROR);
				m_aActions.RemoveOrdered(index);
			}
		}
		s_Runs.Insert(this);
		return true;
	}

	void Update(float timeSlice)
	{
		if (m_eState != MP_EVehicleSequenceState.RUNNING) return;
		if (!m_Vehicle || m_Vehicle.IsDeleted()) { Cancel(); return; }
		float elapsed = (m_Vehicle.GetWorld().GetWorldTime() - m_fSpawnTime) / 1000.0;
		if (!m_bWrecked && !MP_VehicleCrew.IsAlive(m_Vehicle)) Wreck();
		if (m_ActiveMovement && m_bOwnedInput)
		{
			MP_PathRule activePath = MP_PathRule.Cast(m_ActiveMovement);
			if (activePath && m_Navigation.HasArrived())
			{
				if (activePath == m_FinalPath && m_fArrivalTime < 0) m_fArrivalTime = elapsed;
			}
			else if (!m_Navigation.IsRunning())
			{
				m_bMovementCancelled = true;
				PrintFormat("MP_SEQUENCE vehicle=%1 event=movement_cancelled reason=navigation_stopped", m_Vehicle.GetName(), level: LogLevel.DEBUG);
			}
			else if (!m_bRestartEngine && HasEngineFailed())
			{
				m_bMovementCancelled = true;
				PrintFormat("MP_SEQUENCE vehicle=%1 event=movement_cancelled reason=engine_failure", m_Vehicle.GetName(), level: LogLevel.WARNING);
			}
		}
		MP_VehicleSequenceRule movement;
		if (!m_bMovementCancelled && !m_bWrecked)
		{
			for (int index = m_aRules.Count() - 1; index >= 0; index--)
			{
				if (IsMovementDue(m_aRules[index], elapsed)) { movement = m_aRules[index]; break; }
			}
		}
		if (m_bMovementCancelled) { Finish(MP_EVehicleSequenceState.CANCELLED); return; }
		UpdateRouteTriggers(elapsed);
		ApplyActions(elapsed, movement != null);
		if (movement != m_ActiveMovement)
		{
			ReleaseMovement();
			m_ActiveMovement = movement;
			m_fMovementAttempt = elapsed;
			m_bEngineRan = false;
			if (movement) m_aActions.RemoveItemOrdered(m_SpawnEngine);
		}
		if (!movement)
		{
			bool pending;
			foreach (MP_VehicleSequenceRule rule : m_aRules)
				if (rule.m_fStartTime > elapsed) pending = true;
			if (m_bWrecked && m_aActions.IsEmpty()) Finish(MP_EVehicleSequenceState.CANCELLED);
			else if (!m_bWrecked && !pending && m_aActions.IsEmpty()) Finish(MP_EVehicleSequenceState.COMPLETED);
			return;
		}
		if (!m_bOwnedInput)
		{
			if (!m_Navigation.StartSequence(movement, m_fSpawnTime))
			{
				if (m_Navigation.IsWaitingForPilot()) { m_fMovementAttempt = elapsed; return; }
				if (elapsed - m_fMovementAttempt >= 5)
				{
					Finish(MP_EVehicleSequenceState.FAILED);
					Print("MotorPool sequence: could not acquire vehicle controls; movement cancelled", LogLevel.ERROR);
				}
				return;
			}
			m_bOwnedInput = true;
			m_fNextEngineAttempt = elapsed;
		}
		if (m_bOwnsNavigation) m_Navigation.Update(timeSlice);
		MP_ControlRule controls = MP_ControlRule.Cast(movement);
		if (elapsed >= m_fNextEngineAttempt)
		{
			bool engineRunning = !controls || controls.m_bEngineRunning;
			m_Navigation.SetEngineRunning(engineRunning);
			m_fNextEngineAttempt = elapsed + 1;
		}
	}

	// A wreck moves no more, but its timed events still run, such as one that puts
	// its fire out. Engine events and events that wait on movement are dropped.
	protected void Wreck()
	{
		m_bWrecked = true;
		ReleaseMovement();
		m_ActiveMovement = null;
		for (int index = m_aActions.Count() - 1; index >= 0; index--)
		{
			MP_VehicleSequenceAction action = m_aActions[index];
			if (MP_EngineRule.Cast(action) || (action.m_bOnArrival && m_fArrivalTime < 0) || (action.m_TriggerPath && action.m_fTriggeredAt < 0))
				m_aActions.RemoveOrdered(index);
		}
		PrintFormat("MP_SEQUENCE vehicle=%1 event=movement_cancelled reason=wrecked events=%2", m_Vehicle.GetName(), m_aActions.Count(), level: LogLevel.DEBUG);
	}

	// The engine stopped after running under this movement; the once-a-second start retry would otherwise restart it.
	protected bool HasEngineFailed()
	{
		MP_ControlRule controls = MP_ControlRule.Cast(m_ActiveMovement);
		CarControllerComponent controller = CarControllerComponent.Cast(m_Vehicle.FindComponent(CarControllerComponent));
		if (!controller || (controls && !controls.m_bEngineRunning))
			return false;
		if (controller.IsEngineOn())
			m_bEngineRan = true;
		return m_bEngineRan && !controller.IsEngineOn();
	}

	protected bool IsMovementDue(MP_VehicleSequenceRule rule, float elapsed)
	{
		if (elapsed < rule.m_fStartTime) return false;
		MP_ControlRule controls = MP_ControlRule.Cast(rule);
		if (controls) return elapsed < controls.m_fStopTime;
		MP_PathRule path = MP_PathRule.Cast(rule);
		if (!path || path.m_Path.m_bEnded) return false;
		return path.m_fStopTime == 0 || elapsed < path.m_fStopTime;
	}

	protected void ApplyActions(float elapsed, bool movementOwnsEngine)
	{
		// Select by due time, retaining authored order for equal times across each event source.
		array<MP_VehicleSequenceAction> due = {};
		foreach (MP_VehicleSequenceAction action : m_aActions)
		{
			if (action.m_bOnArrival && m_fArrivalTime < 0) continue;
			if (action.m_TriggerPath && action.m_fTriggeredAt < 0) continue;
			if (DueTime(action) > elapsed) continue;
			int index = due.Count();
			while (index > 0 && DueTime(due[index - 1]) > DueTime(action)) index--;
			due.InsertAt(action, index);
		}
		foreach (MP_VehicleSequenceAction action : due)
		{
			if (movementOwnsEngine && MP_EngineRule.Cast(action))
			{
				m_aActions.RemoveItemOrdered(action);
				continue;
			}
			string reason;
			bool applied;
			MP_EngineRule engine = MP_EngineRule.Cast(action);
			if (engine && m_Navigation) applied = m_Navigation.SetEngineRunning(engine.m_bEngineRunning);
			else applied = action.Apply(m_Vehicle, reason);
			if (!applied)
			{
				if (elapsed - DueTime(action) < 5) break;
				PrintFormat("MP_SEQUENCE vehicle=%1 event=action_skipped type=%2 reason=%3", m_Vehicle.GetName(), action.Type(), reason, level: LogLevel.WARNING);
			}
			m_aActions.RemoveItemOrdered(action);
		}
	}

	protected float DueTime(MP_VehicleSequenceAction action)
	{
		if (action.m_TriggerPath) return action.m_fTriggeredAt + action.m_fStartTime;
		if (action.m_bOnArrival) return m_fArrivalTime + action.m_fStartTime;
		return action.m_fStartTime;
	}

	protected void UpdateRouteTriggers(float elapsed)
	{
		foreach (MP_VehicleSequenceAction action : m_aActions)
		{
			if (!action.m_TriggerPath || action.m_fTriggeredAt >= 0) continue;
			MP_VehiclePath path = action.m_TriggerPath;
			if (!path || path.m_fProgress < 0 || !m_bOwnedInput || !m_Navigation.IsFollowingPath() || m_Navigation.GetPath() != path) continue;
			if (path.HasPassed(action.m_fRouteDistance, m_Vehicle.GetOrigin())) action.m_fTriggeredAt = elapsed;
		}
	}

	protected void ReleaseMovement()
	{
		if (m_bOwnedInput && m_Navigation) m_Navigation.Shutdown();
		m_bOwnedInput = false;
	}

	MP_EVehicleSequenceState GetState() { return m_eState; }
	MP_VehicleNavigationDriver GetNavigation() { return m_Navigation; }

	static MP_VehicleNavigationDriver FindNavigation(IEntity vehicle)
	{
		foreach (MP_VehicleSequence run : s_Runs)
			if (run && run.m_Vehicle == vehicle && run.m_Navigation && run.m_Navigation.IsRunning()) return run.m_Navigation;
		return null;
	}

	void Cancel()
	{
		if (m_eState == MP_EVehicleSequenceState.RUNNING) Finish(MP_EVehicleSequenceState.CANCELLED);
	}

	protected void Finish(MP_EVehicleSequenceState state)
	{
		ReleaseMovement();
		if (m_bOwnsNavigation && m_Navigation) m_Navigation.Shutdown();
		m_aActions.Clear();
		m_eState = state;
		s_Runs.RemoveItem(this);
	}

	void ~MP_VehicleSequence() { Cancel(); }
}
