[ComponentEditorProps(category: "GameScripted/Mil Slop/Everon", description: "MotorPool adapter for the Cessna's battery, propeller throttle and engine RPM.")]
class MS_CessnaAircraftAdapterComponentClass : MP_PropellerFlightAdapterComponentClass {}

class MS_CessnaAircraftAdapterComponent : MP_PropellerFlightAdapterComponent
{
	protected bool m_bPilotSeeded;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient() || !m_Controller)
			return;
		m_Controller.SetPersistentHandBrake(true);
		VehicleWheeledSimulation wheels = m_Controller.GetSimulation();
		if (wheels) wheels.SetBreak(1, true);
	}

	override bool IsPrepared()
	{
		C172_EngineController engine = C172_EngineController.Cast(GetOwner().FindComponent(C172_EngineController));
		// Native car engine state is local to the physics owner. Other peers use
		// the Cessna controller's replicated power state for startup confirmation.
		return engine && engine.IsEngineOn() && (!OwnsPhysics() || super.IsPrepared());
	}

	protected override void UpdatePhysics(float timeSlice)
	{
		super.UpdatePhysics(timeSlice);
		// PFC skips PollInput on clients while another pilot owns the plane.
		if (m_bPilotSeeded && !OwnsPhysics())
			m_bPilotSeeded = false;
	}

	bool BeginPilotInput()
	{
		if (m_bPilotSeeded || !m_Replication || !m_Replication.IsOwnerProxy()) return false;
		m_bPilotSeeded = true;
		return true;
	}

	override void SetLandingConfiguration()
	{
		C172_FlapsController flaps = C172_FlapsController.Cast(GetOwner().FindComponent(C172_FlapsController));
		if (flaps && flaps.GetFlapTarget() == 0) flaps.RequestToggle();
	}

	override bool StartAircraft(float throttle)
	{
		IEntity owner = GetOwner();
		C172_EngineController engine = C172_EngineController.Cast(owner.FindComponent(C172_EngineController));
		C172_FlightController flight = C172_FlightController.Cast(owner.FindComponent(C172_FlightController));
		C172_FlightModel model = C172_FlightModel.Cast(owner.FindComponent(C172_FlightModel));
		if (!engine || !flight || !model || !model.MP_SetSpawnRPM(throttle))
			return false;
		engine.MS_StartForMotorPool();
		flight.MP_SetThrottle(throttle);
		m_bPilotSeeded = m_Replication && m_Replication.IsOwnerProxy();
		return engine.IsEngineOn() && m_Controller && m_Controller.IsEngineOn();
	}

	protected override void StopAircraft()
	{
		super.StopAircraft();
		C172_EngineController engine = C172_EngineController.Cast(GetOwner().FindComponent(C172_EngineController));
		if (engine && engine.IsEngineOn()) engine.RequestToggleEngine();
	}
}

modded class C172_FlightController
{
	protected MS_CessnaAircraftAdapterComponent m_MSCessna;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_MSCessna = MS_CessnaAircraftAdapterComponent.Cast(owner.FindComponent(MS_CessnaAircraftAdapterComponent));
	}

	override void PollInput(float timeSlice)
	{
		if (m_MSCessna && m_MSCessna.IsMotorPoolAircraft() && m_SignalsMgr && m_MSCessna.BeginPilotInput())
		{
			if (m_iSigThrottle >= 0)
				SetThrottleLocal(m_SignalsMgr.GetSignalValue(m_iSigThrottle));
			C172_FlightModel model = C172_FlightModel.Cast(GetOwner().FindComponent(C172_FlightModel));
			if (model)
				model.MP_RestoreRPM();
		}
		super.PollInput(timeSlice);
	}

	override float GetPitchInput()
	{
		if (m_bMPAutomated) return m_fPitchInput;
		return super.GetPitchInput();
	}

	override void MP_ReleaseControls(float pitchTrim)
	{
		super.MP_ReleaseControls(pitchTrim);
		if (m_TrimController) m_TrimController.MS_PrepareHandoff(pitchTrim);
	}

	override void MP_SetThrottle(float throttle)
	{
		SetThrottleLocal(throttle);
		if (m_SignalsMgr && m_iSigThrottle >= 0)
			m_SignalsMgr.SetSignalValue(m_iSigThrottle, throttle);
	}
}

modded class C172_EngineController
{
	void MS_StartForMotorPool()
	{
		bool changed = !IsEngineOn();
		ApplyState(EC172PowerState.ENGINE_ON, true);
		if (HasNativeAuthority() && m_VehicleCtrl && !m_VehicleCtrl.IsEngineOn())
			m_VehicleCtrl.ForceStartEngine();
		if (changed)
			BroadcastState(EC172PowerState.ENGINE_ON);
	}
}

modded class C172_FlightModel
{
	protected override float MP_StartupIdleRPM()
	{
		if (m_bCachedConfig) return m_fConfiguredIdleRPM;
		return super.MP_StartupIdleRPM();
	}

	override bool MP_SetSpawnRPM(float throttle)
	{
		if (!super.MP_SetSpawnRPM(throttle)) return false;
		if (m_SignalsMgr && m_iSigRotorRPMScaled >= 0 && m_fMaxRPM > 0)
			m_SignalsMgr.SetSignalValue(m_iSigRotorRPMScaled, m_fAudioRPMFloor + m_fEngineRPM / m_fMaxRPM * m_fAudioRPMRange);
		m_bWasEngineOn = true;
		m_fEngineOnTimer = m_fStartupDurationSec;
		return true;
	}
}

modded class C172_TrimController
{
	void MS_PrepareHandoff(float trim)
	{
		SetTrimLocal(trim);
		// A teleport or released automation must not become a pitch-rate spike in the auto-trim capture.
		m_bPrevPitchValid = false;
		m_fPitchRateDeg = 0;
	}
}
