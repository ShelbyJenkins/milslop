[ComponentEditorProps(category: "GameScripted/MotorPool/Flight", description: "Uncrewed takeoff from a runway or moving deck. Holds until Start Time, rolls along the surface heading, rotates at Rotate Speed, then climbs until Stop Time. A seated pilot takes over.")]
class MP_AircraftTakeoffComponentClass : ScriptComponentClass
{
}

class MP_AircraftTakeoffComponent : ScriptComponent
{
	[Attribute("23", UIWidgets.EditBox, "Seconds since spawn at which the takeoff roll begins. The engine starts at idle on spawn.", params: "0 inf 0.1")]
	protected float m_fStartTime;

	[Attribute("150", UIWidgets.EditBox, "Seconds since spawn at which scripted flight ends. Must be later than Start Time. Controls centre at the current throttle; adapters with trim can retain the current pitch input as trim.", params: "0 inf 0.1")]
	protected float m_fStopTime;

	[Attribute("50", UIWidgets.EditBox, "Forward speed over the ground in m/s at which the nose is raised. The surface's speed counts toward it.", params: "0 100 0.1")]
	protected float m_fRotateSpeed;

	[Attribute("14", UIWidgets.EditBox, "Nose-up pitch in degrees held during the climb.", params: "0 30 0.1")]
	protected float m_fClimbPitch;

	//! The settled plane may move this fast against the deck where it is tied down, in m/s.
	static const float TIE_DOWN_SPEED = 0.3;
	// Suspension speed also crosses zero at peak compression.
	static const float TIE_DOWN_SETTLE_SECONDS = 2;

	[Attribute("", UIWidgets.EditBox, "Runway or deck marker entity name. Its +Z is the takeoff heading. Empty uses the physical surface under the wheels.")]
	protected string m_sRunwayEntity;
	protected ref MP_AircraftTakeoffControls m_Controls;

	protected Vehicle m_Plane;
	protected IEntity m_Surface;
	protected bool m_bSurfaceFound;
	protected Physics6DOFJoint m_TieDown;
	protected float m_fSettledTime;
	protected float m_fSpawnTime;
	protected float m_fNextEngineStart;
	protected bool m_bEnginePending;
	protected bool m_bEngaged;
	protected bool m_bRolling;
	protected bool m_bClimbing;
	protected bool m_bFinished;
	protected vector m_vRunway;
	protected float m_fPitchTrim;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		m_Plane = Vehicle.Cast(owner);
		if (!m_Plane || m_fStopTime <= m_fStartTime)
		{
			Print("MotorPool takeoff: needs a supported aircraft and a Stop Time later than Start Time; takeoff disabled", LogLevel.ERROR);
			return;
		}
		m_fSpawnTime = owner.GetWorld().GetWorldTime();
		m_bEnginePending = true;
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		float elapsed = (owner.GetWorld().GetWorldTime() - m_fSpawnTime) / 1000.0;
		if (m_bEnginePending && elapsed >= m_fNextEngineStart)
		{
			m_fNextEngineStart = elapsed + 1;
			m_bEnginePending = !StartEngine();
		}
		if (!m_bFinished)
			UpdateTakeoff(elapsed, timeSlice);
		if (m_bFinished && !m_bEnginePending)
			ClearEventMask(owner, EntityEvent.FRAME);
	}

	protected void UpdateTakeoff(float elapsed, float timeSlice)
	{
		if (!m_bEngaged)
		{
			if (IsPiloted())
			{
				Finish();
				return;
			}
			if (!FindSurface())
			{
				if (elapsed - m_fStartTime < 5)
					return;
				Print("MotorPool takeoff: no runway or supporting deck was found; takeoff skipped after five seconds", LogLevel.ERROR);
				Finish();
				return;
			}
			if (!Engage())
			{
				Print("MotorPool takeoff: needs a supported aircraft; takeoff skipped", LogLevel.ERROR);
				Finish();
				return;
			}
		}

		string reason = ReleaseReason();
		if (elapsed >= m_fStopTime)
			reason = "stop_time";
		if (!reason.IsEmpty())
		{
			if (reason != "pilot_seated" && reason != "stop_time")
				PrintFormat("MP_FLIGHT_TAKEOFF event=released reason=%1 t=%2 position=%3", reason, elapsed, m_Plane.GetOrigin(), level: LogLevel.DEBUG);
			Release();
			Finish();
			return;
		}
		if (elapsed < m_fStartTime)
		{
			if (!m_TieDown && m_fSettledTime >= TIE_DOWN_SETTLE_SECONDS)
				TieDown();
			return;
		}

		if (!m_bRolling)
		{
			ReleaseTieDown();
			StartEngine();
			m_vRunway = m_Surface.CoordToLocal(m_Plane.GetOrigin());
			m_bRolling = true;
			m_Controls.m_bBrake = false;
			m_Plane.GetPhysics().SetActive(ActiveState.ACTIVE);
		}
		Fly(timeSlice);
	}

	//! Takes the plane's controls, held at idle with its brakes set, until the roll starts.
	protected bool Engage()
	{
		if (!MP_VehiclePlatform.Wheels(m_Plane)) return false;
		m_Controls = new MP_AircraftTakeoffControls();
		if (!m_Controls.Start(m_Plane)) return false;
		m_Controls.m_bGroundControls = true;
		m_Controls.m_bBrake = true;
		m_bEngaged = true;
		// Per-body simulation callbacks stop when the aircraft sleeps.
		SetEventMask(m_Plane, EntityEvent.POSTFIXEDFRAME);
		return true;
	}

	override void EOnPostFixedFrame(IEntity owner, float timeSlice)
	{
		if (!WheelsOnSurface() || MP_VehiclePlatform.RelativeVelocity(m_Plane, m_Surface).Length() > TIE_DOWN_SPEED)
			m_fSettledTime = 0;
		else
			m_fSettledTime += timeSlice;
	}

	protected IEntity FindSurface()
	{
		if (m_Surface || m_bSurfaceFound) return m_Surface;
		if (!m_sRunwayEntity.IsEmpty())
			m_Surface = GetOwner().GetWorld().FindEntityByName(m_sRunwayEntity);
		else
			m_Surface = MP_VehiclePlatform.FindWheelSurface(m_Plane);
		m_bSurfaceFound = m_Surface != null;
		return m_Surface;
	}

	protected bool IsPiloted()
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(m_Plane);
		return seat && seat.GetOccupant();
	}

	//! Why scripted flight must end now: a seated pilot takes over, the plane is wrecked or its supporting surface is gone.
	protected string ReleaseReason()
	{
		if (IsPiloted())
			return "pilot_seated";
		if (!m_Controls || !m_Controls.m_Adapter)
			return "control_released";
		if (m_bSurfaceFound && !m_Surface)
			return "surface_gone";
		if (!MP_VehicleCrew.IsAlive(m_Plane))
			return "wrecked";
		return string.Empty;
	}

	//! Starts the engine without a pilot's startup.
	//! \return true once the engine runs
	protected bool StartEngine()
	{
		if (!MP_VehicleCrew.IsAlive(m_Plane)) return false;
		MP_AircraftAdapterComponent adapter = MP_AircraftAdapterComponent.Cast(m_Plane.FindComponent(MP_AircraftAdapterComponent));
		return adapter && adapter.StartAircraft(0);
	}

	protected void TieDown()
	{
		IEntity surface = m_Surface.GetRootParent();
		Physics surfacePhysics = surface.GetPhysics();
		vector planeTransform[4];
		vector planeFrame[4];
		m_Plane.GetPhysics().GetDirectWorldTransform(planeTransform);
		Math3D.MatrixIdentity4(planeFrame);
		if (surfacePhysics)
		{
			vector surfaceTransform[4];
			vector surfaceFrame[4];
			surfacePhysics.GetDirectWorldTransform(surfaceTransform);
			Math3D.MatrixInvMultiply4(surfaceTransform, planeTransform, surfaceFrame);
			m_TieDown = PhysicsJoint.Create6DOF(surface, m_Plane, surfaceFrame, planeFrame, false);
		}
		else
			m_TieDown = PhysicsJoint.Create6DOF(m_Plane, null, planeFrame, planeTransform, false);
		if (!m_TieDown) return;
		ClearEventMask(m_Plane, EntityEvent.POSTFIXEDFRAME);
		m_TieDown.SetLinearLimits(vector.Zero, vector.Zero);
		m_TieDown.SetAngularLimits(vector.Zero, vector.Zero);
	}

	protected void ReleaseTieDown()
	{
		if (m_Plane) ClearEventMask(m_Plane, EntityEvent.POSTFIXEDFRAME);
		if (m_TieDown)
			m_TieDown.Destroy();
		m_TieDown = null;
	}

	//! True while any wheel touches the supporting surface.
	protected bool WheelsOnSurface()
	{
		return m_Surface && MP_VehiclePlatform.HasWheelContact(m_Plane, m_Surface, 1, !m_Surface.GetRootParent().GetPhysics());
	}

	//! Rolls along the marked runway lane at full throttle, then holds Climb Pitch with wings level.
	protected void Fly(float timeSlice)
	{
		MP_AircraftFlightProfile profile = m_Controls.m_Adapter.GetFlightProfile();
		vector local = m_Surface.CoordToLocal(m_Plane.GetOrigin());
		vector transform[4];
		m_Plane.GetWorldTransform(transform);
		float speed = vector.Dot(m_Plane.GetPhysics().GetVelocity(), transform[2]);
		if (!m_bClimbing && speed >= m_fRotateSpeed)
			m_bClimbing = true;
		float targetPitch;
		if (m_bClimbing)
			targetPitch = m_fClimbPitch;
		float pitch = Math.Asin(Math.Clamp(transform[2][1], -1, 1)) * Math.RAD2DEG;
		vector angular = m_Plane.VectorToLocal(m_Plane.GetPhysics().GetAngularVelocity()) * Math.RAD2DEG;
		float bank = Math.Atan2(transform[0][1], transform[1][1]) * Math.RAD2DEG;
		vector forward = m_Surface.VectorToLocal(transform[2]);
		float heading = Math.Atan2(forward[0], forward[2]) * Math.RAD2DEG;
		if (m_bClimbing)
			m_fPitchTrim = Math.Clamp(m_fPitchTrim + (targetPitch - pitch) * profile.m_vPitchResponse[2] * timeSlice, -0.4, 0.4);
		m_Controls.m_fPitch = Math.Clamp(m_fPitchTrim + (targetPitch - pitch) * profile.m_vPitchResponse[0] + angular[0] * profile.m_vPitchResponse[1], -0.6, 0.6);
		m_Controls.m_fRoll = Math.Clamp(bank * profile.m_vRollResponse[0] + angular[2] * profile.m_vRollResponse[1], -0.5, 0.5);
		if (WheelsOnSurface())
			m_Controls.m_fYaw = Math.Clamp(heading * 0.04 + (local[0] - m_vRunway[0]) * 0.06 + angular[1] * 0.025, -0.4, 0.4);
		else
			m_Controls.m_fYaw = Math.Clamp(-heading * 0.04 - angular[1] * 0.025, -0.4, 0.4);
		m_Controls.m_fThrottle = 1;
	}

	//! Hands the plane back to its own inputs with the current throttle and pitch as trim.
	protected void Release()
	{
		ReleaseTieDown();
		float pitchTrim;
		if (m_Controls) pitchTrim = m_Controls.m_fPitch;
		Disengage(pitchTrim);
	}

	protected void Disengage(float pitchTrim = 0)
	{
		m_bEngaged = false;
		if (m_Controls) m_Controls.Stop(pitchTrim);
		m_Controls = null;
	}

	protected void Finish()
	{
		m_bFinished = true;
		m_bEnginePending = false;
	}

	override void OnDelete(IEntity owner)
	{
		ReleaseTieDown();
		Disengage();
		super.OnDelete(owner);
	}
}

class MP_AircraftTakeoffControls : MP_AircraftControlSource
{
	override bool Controls(float timeSlice) { return true; }
}
