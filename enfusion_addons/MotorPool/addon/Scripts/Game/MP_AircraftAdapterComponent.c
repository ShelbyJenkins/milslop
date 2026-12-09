[BaseContainerProps()]
class MP_AircraftFlightProfile
{
	[Attribute("25", UIWidgets.EditBox, "Minimum speed in m/s before an air-spawn pilot begins steering; also the low-speed floor used by the controller.", "1 150 1")]
	float m_fMinimumFlyingSpeed;
	[Attribute("0.06 0.035 0.005", UIWidgets.Coords, "Pitch response: angle gain, angular-rate damping and integral gain.")]
	vector m_vPitchResponse;
	[Attribute("0.06 0.035 1.2", UIWidgets.Coords, "Roll response: bank gain, angular-rate damping and heading-to-bank gain.")]
	vector m_vRollResponse;
	[Attribute("0.04 0.006 0.4", UIWidgets.Coords, "Speed response: speed gain, integral gain and maximum accumulated throttle correction.")]
	vector m_vSpeedResponse;
	[Attribute("0.025 0.015 0.3", UIWidgets.Coords, "Yaw response: sideslip gain, turn-rate gain and maximum rudder input.")]
	vector m_vYawResponse;
	[Attribute("0.65 0.65 0.4", UIWidgets.Coords, "Cruise control limits: elevator, aileron and accumulated pitch trim, each in 0..1.")]
	vector m_vControlLimits;
	[Attribute("-10", UIWidgets.EditBox, "Minimum commanded pitch in degrees.", "-45 0 1")]
	float m_fMinimumPitch;
	[Attribute("14", UIWidgets.EditBox, "Maximum commanded pitch in degrees.", "0 45 1")]
	float m_fMaximumPitch;
	[Attribute("2.5", UIWidgets.EditBox, "Height above the touchdown origin in metres at which landing flare begins.", "0.1 20 0.1")]
	float m_fFlareHeight;
	[Attribute("0.8", UIWidgets.EditBox, "Flare descent speed relative to the landing surface, in m/s.", "0.1 5 0.1")]
	float m_fFlareSinkRate;
	[Attribute("4", UIWidgets.EditBox, "Speed reduction from approach to flare, in m/s.", "0 30 1")]
	float m_fFlareSpeedReduction;
}

// Guidance produces normalized inputs; the aircraft adapter owns their meaning
// in a particular flight mod and the point at which its simulation consumes them.
class MP_AircraftControlSource
{
	IEntity m_Plane;
	IEntity m_Driver;
	MP_AircraftAdapterComponent m_Adapter;
	float m_fPitch;
	float m_fRoll;
	float m_fYaw;
	float m_fThrottle;
	bool m_bGroundControls;
	bool m_bBrake;
	protected bool m_bUncrewed;

	bool Start(IEntity plane, IEntity driver = null, SCR_AIGroup group = null)
	{
		if (m_Adapter || !plane || Replication.IsClient()) return false;
		m_Plane = plane;
		m_Driver = driver;
		m_bUncrewed = driver == null;
		MP_AircraftAdapterComponent adapter = MP_AircraftAdapterComponent.Cast(plane.FindComponent(MP_AircraftAdapterComponent));
		if (!adapter || !CanControl() || !adapter.Engage(this)) return false;
		m_Adapter = adapter;
		if (driver) MP_VehicleAI.PauseDriver(driver, group);
		return true;
	}

	bool CanControl()
	{
		if (!m_Plane || m_Plane.IsDeleted() || !m_Plane.GetPhysics() || Replication.IsClient()) return false;
		RplComponent replication = RplComponent.Cast(m_Plane.FindComponent(RplComponent));
		if (replication && !replication.IsOwner()) return false;
		if (!MP_VehicleCrew.IsAlive(m_Plane)) return false;
		if (m_bUncrewed)
		{
			BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(m_Plane);
			return seat && !seat.GetOccupant();
		}
		return MP_VehicleCrew.IsConscious(m_Driver) && !MP_VehicleCrew.IsPlayer(m_Driver) && MP_VehicleCrew.IsPilotSeated(m_Plane, m_Driver);
	}

	bool Controls(float timeSlice) { return false; }

	void Stop(float pitchTrim = 0)
	{
		if (m_Adapter) m_Adapter.Release(this, pitchTrim);
		m_Adapter = null;
	}
}

[ComponentEditorProps(category: "GameScripted/MotorPool/Flight", description: "Flight-mod adapter for MotorPool startup and AI controls. Use a concrete adapter matching the aircraft's flight controller.")]
class MP_AircraftAdapterComponentClass : MP_AirplaneSpawnComponentClass {}

class MP_AircraftAdapterComponent : MP_AirplaneSpawnComponent
{
	[Attribute("", UIWidgets.Object, "Aircraft response tuning. Defaults match the Cessna; tune for the selected flight model.")]
	protected ref MP_AircraftFlightProfile m_FlightProfile;
	protected ref MP_AircraftControlSource m_Source;
	protected bool m_bHasControls;

	MP_AircraftFlightProfile GetFlightProfile() { return m_FlightProfile; }
	bool SupportsControls() { return false; }
	void SetLandingConfiguration() {}
	protected void ReleaseControls(float pitchTrim) {}
	protected float GroundSteering(float yaw) { return yaw; }
	protected void StopAircraft() { if (m_Controller) m_Controller.StopEngine(true); }

	void ParkAircraft()
	{
		if (!OwnsPhysics() || !m_Controller) return;
		ReleaseControls(0);
		StopAircraft();
		m_Controller.SetPersistentHandBrake(true);
		VehicleWheeledSimulation wheels = m_Controller.GetSimulation();
		if (wheels)
		{
			wheels.SetBreak(1, true);
			wheels.SetSteering(0);
		}
		MP_VehicleActivity.Sleep(GetOwner());
	}

	bool Engage(MP_AircraftControlSource source)
	{
		if (m_Source || !m_FlightProfile || !SupportsControls() || !OwnsPhysics()) return false;
		m_Source = source;
		// An uncrewed takeoff may start without a pad; it still needs the
		// aircraft adapter's ownership handover and released-brake behavior.
		if (!m_bConfigured)
		{
			m_bConfigured = true;
			Replication.BumpMe();
		}
		return true;
	}

	void Release(MP_AircraftControlSource source, float pitchTrim = 0)
	{
		if (m_Source != source) return;
		m_Source = null;
		m_bHasControls = false;
		if (OwnsPhysics()) ReleaseControls(pitchTrim);
	}

	// Call once from the flight mod's input poll, immediately before it reads
	// pitch/roll/yaw/throttle. A null result leaves normal player input in charge.
	MP_AircraftControlSource PollControls(float timeSlice)
	{
		m_bHasControls = false;
		if (!m_Source) return null;
		if (!m_Source.CanControl())
		{
			m_Source.Stop();
			return null;
		}
		m_bHasControls = m_Source.Controls(timeSlice);
		if (m_bHasControls) return m_Source;
		return null;
	}

	protected override void UpdatePhysics(float timeSlice)
	{
		super.UpdatePhysics(timeSlice);
		if (m_Source && !m_Source.CanControl()) m_Source.Stop();
		if (!m_Source || !m_bHasControls || !m_Source.m_bGroundControls || !m_Controller) return;
		VehicleWheeledSimulation wheels = m_Controller.GetSimulation();
		if (!wheels) return;
		m_Controller.SetPersistentHandBrake(m_Source.m_bBrake);
		wheels.SetBreak(m_Source.m_bBrake, m_Source.m_bBrake);
		wheels.SetSteering(GroundSteering(m_Source.m_fYaw));
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Source) m_Source.Stop();
		super.OnDelete(owner);
	}
}
