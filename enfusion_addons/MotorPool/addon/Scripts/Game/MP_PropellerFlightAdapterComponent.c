[ComponentEditorProps(category: "GameScripted/MotorPool/Flight", description: "MotorPool adapter for aircraft using Propeller Flight Core's standard controller, flight model and native engine. Aircraft with custom power, trim or flap systems can extend this adapter.")]
class MP_PropellerFlightAdapterComponentClass : MP_AircraftAdapterComponentClass {}

class MP_PropellerFlightAdapterComponent : MP_AircraftAdapterComponent
{
	protected PFC_NwkMovementComponent m_PilotMotion;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (Replication.IsServer() && m_Replication)
			m_PilotMotion = PFC_NwkMovementComponent.Cast(owner.FindComponent(PFC_NwkMovementComponent));
	}

	protected override void UpdatePhysics(float timeSlice)
	{
		super.UpdatePhysics(timeSlice);
		if (m_PilotMotion) m_PilotMotion.MP_ApplyPilotState();
	}

	override bool SupportsControls()
	{
		return GetOwner().FindComponent(PFC_FlightController) && GetOwner().FindComponent(PFC_FlightModel);
	}

	override bool StartAircraft(float throttle)
	{
		PFC_FlightController flight = PFC_FlightController.Cast(GetOwner().FindComponent(PFC_FlightController));
		PFC_FlightModel model = PFC_FlightModel.Cast(GetOwner().FindComponent(PFC_FlightModel));
		if (!m_Controller || !flight || !model || !model.MP_SetSpawnRPM(throttle)) return false;
		m_Controller.ForceStartEngine();
		flight.MP_SetThrottle(throttle);
		return m_Controller.IsEngineOn();
	}

	protected override void UpdateReleasedBrakes(VehicleWheeledSimulation wheels)
	{
		// PFC suppresses CarThrust, which reapplies the native idle brake each step.
		float brake;
		if (m_Controller.GetHandBrake()) brake = 1;
		wheels.SetBreak(brake, m_Controller.GetHandBrake());
	}

	protected override float GroundSteering(float yaw)
	{
		PFC_FlightController flight = PFC_FlightController.Cast(GetOwner().FindComponent(PFC_FlightController));
		if (flight) return yaw * flight.GetGroundSteerScale();
		return 0;
	}

	protected override void ReleaseControls(float pitchTrim)
	{
		PFC_FlightController flight = PFC_FlightController.Cast(GetOwner().FindComponent(PFC_FlightController));
		if (flight) flight.MP_ReleaseControls(pitchTrim);
	}

	protected override void StopAircraft()
	{
		PFC_FlightController flight = PFC_FlightController.Cast(GetOwner().FindComponent(PFC_FlightController));
		if (flight) flight.MP_SetThrottle(0);
		super.StopAircraft();
	}
}

modded class PFC_NwkMovementComponent
{
	protected bool m_bMPReceivedMotion;
	protected RplIdentity m_MPPilot = RplIdentity.Invalid();
	protected float m_fMPAppliedMs;

	protected void MP_SetPilot(RplIdentity pilot)
	{
		if (pilot == m_MPPilot) return;
		// Different pilots timestamp samples from different local clocks.
		m_MPPilot = pilot;
		ClearBuffer();
		m_bDelayInit = false;
		m_bCtrlStateValid = false;
		m_fMPAppliedMs = -1;
	}

	protected override void IngestState(vector pos, float q[4], vector vel, vector angVel, int ctrlPacked, int cfgPacked, float senderMs)
	{
		if (Replication.IsServer() && !m_RplComponent.IsOwner() && m_bInterpolate && m_Owner.FindComponent(MP_PropellerFlightAdapterComponent))
		{
			Physics body = m_Owner.GetPhysics();
			if (body && body.IsDynamic() && !body.IsKinematic())
			{
				MP_SetPilot(Replication.FindOwner(m_RplComponent.Id()));
				if (!m_MPPilot.IsValid() || (!m_aSnapT.IsEmpty() && senderMs <= m_aSnapT[m_aSnapT.Count() - 1])) return;
			}
		}
		// Movement can arrive before the release RPC. Keep the first flying sample and discard only staging history.
		else if (!m_bMPReceivedMotion && vel != vector.Zero && !m_RplComponent.IsOwner())
		{
			m_bMPReceivedMotion = true;
			MP_AirplaneSpawnComponent spawn = MP_AirplaneSpawnComponent.Cast(m_Owner.FindComponent(MP_AirplaneSpawnComponent));
			if (spawn && spawn.IsAirborneSpawn())
			{
				// Blending launch speed with a second-old stationary sample pulls the plane backwards.
				ClearBuffer();
				m_fRecvIntervalMs = 0;
			}
		}
		super.IngestState(pos, q, vel, angVel, ctrlPacked, cfgPacked, senderMs);
	}

	protected override void ApplyFromBuffer(Physics physics, float timeSlice)
	{
		if (!m_MPPilot.IsValid() || !physics.IsDynamic() || physics.IsKinematic())
			super.ApplyFromBuffer(physics, timeSlice);
	}

	// Leave contacts and motion between pilot reports to the native vehicle step.
	void MP_ApplyPilotState()
	{
		if (!m_MPPilot.IsValid()) return;
		if (m_RplComponent.IsOwner() || Replication.FindOwner(m_RplComponent.Id()) != m_MPPilot)
		{
			MP_SetPilot(RplIdentity.Invalid());
			return;
		}
		int last = m_aSnapT.Count() - 1;
		if (last < 0 || m_aSnapT[last] <= m_fMPAppliedMs) return;
		Physics body = m_Owner.GetPhysics();
		if (!body || !body.IsDynamic() || body.IsKinematic()) return;
		m_fMPAppliedMs = m_aSnapT[last];
		m_vCtrlState = m_aSnapCtrl[last];
		m_vCfgState = m_aSnapCfg[last];
		m_bCtrlStateValid = true;
		float q[4];
		GetSnapQuat(last, q);
		ApplyPose(body, m_aSnapPos[last], q, m_aSnapVel[last], m_aSnapAngVel[last]);
	}
}

modded class PFC_FlightController
{
	protected MP_AircraftAdapterComponent m_MPAircraft;
	protected bool m_bMPAutomated;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_MPAircraft = MP_AircraftAdapterComponent.Cast(owner.FindComponent(MP_AircraftAdapterComponent));
	}

	override void PollInput(float timeSlice)
	{
		MP_AircraftControlSource source;
		if (m_MPAircraft && (!m_RplComponent || m_RplComponent.IsOwner()))
			source = m_MPAircraft.PollControls(timeSlice);
		m_bMPAutomated = source != null;
		if (!source)
		{
			super.PollInput(timeSlice);
			return;
		}
		m_bLocalPilotActive = false;
		m_fPitchInput = Math.Clamp(source.m_fPitch, -1, 1);
		m_fRollInput = Math.Clamp(source.m_fRoll, -1, 1);
		m_fYawInput = Math.Clamp(source.m_fYaw, -1, 1);
		MP_SetThrottle(source.m_fThrottle);
	}

	void MP_SetThrottle(float throttle) { SetThrottleLocal(throttle); }

	void MP_ReleaseControls(float pitchTrim)
	{
		m_bMPAutomated = false;
		m_fPitchInput = 0;
		m_fRollInput = 0;
		m_fYawInput = 0;
	}
}

modded class PFC_FlightModel
{
	protected bool m_bMPSleepCrewDirty = true;

	void MP_InvalidateSleepCrew() { m_bMPSleepCrewDirty = true; }

	protected override void OnSleepCompartmentEntered(IEntity vehicle, BaseCompartmentManagerComponent mgr, IEntity occupant, int managerId, int slotID)
	{
		super.OnSleepCompartmentEntered(vehicle, mgr, occupant, managerId, slotID);
		MP_InvalidateSleepCrew();
	}

	protected override void OnSleepCompartmentLeft(IEntity vehicle, BaseCompartmentManagerComponent mgr, IEntity occupant, int managerId, int slotID)
	{
		super.OnSleepCompartmentLeft(vehicle, mgr, occupant, managerId, slotID);
		MP_InvalidateSleepCrew();
	}

	protected override bool UpdateSimSleep(IEntity owner, Physics physics, float throttle)
	{
		if (m_bMPSleepCrewDirty)
		{
			BaseCompartmentManagerComponent manager = BaseCompartmentManagerComponent.Cast(owner.FindComponent(BaseCompartmentManagerComponent));
			array<BaseCompartmentSlot> seats = {};
			if (manager) manager.GetCompartments(seats);
			m_iOccupantCount = 0;
			// Only managed seats raise the events that invalidate this count.
			foreach (BaseCompartmentSlot seat : seats)
				if (seat && MP_VehicleCrew.IsAlive(seat.GetOccupant())) m_iOccupantCount++;
			m_bMPSleepCrewDirty = false;
		}
		return super.UpdateSimSleep(owner, physics, throttle);
	}

	protected float MP_StartupIdleRPM() { return m_fIdleRPM; }

	bool MP_SetSpawnRPM(float throttle)
	{
		if (m_aEngineRPMs.IsEmpty()) return false;
		m_fEngineRPM = Math.Lerp(MP_StartupIdleRPM(), m_fMaxRPM, Math.Clamp(throttle, 0, 1));
		for (int engine = 0; engine < m_aEngineRPMs.Count(); engine++)
		{
			m_aEngineRPMs[engine] = m_fEngineRPM;
			if (m_SignalsMgr && engine < m_aSigEngineRPMs.Count() && m_fMaxRPM > 0)
				m_SignalsMgr.SetSignalValue(m_aSigEngineRPMs[engine], m_fEngineRPM / m_fMaxRPM);
		}
		return true;
	}

	void MP_RestoreRPM()
	{
		if (!m_SignalsMgr || m_aSigEngineRPMs.Count() != m_aEngineRPMs.Count()) return;
		float total;
		for (int engine = 0; engine < m_aEngineRPMs.Count(); engine++)
		{
			float rpm = m_SignalsMgr.GetSignalValue(m_aSigEngineRPMs[engine]) * m_fMaxRPM;
			m_aEngineRPMs[engine] = rpm;
			total += rpm;
		}
		if (!m_aEngineRPMs.IsEmpty()) m_fEngineRPM = total / m_aEngineRPMs.Count();
	}
}
