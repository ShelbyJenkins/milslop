//! Cargo replacement for the retired wheeled-driving experiment in Demo Deck.
//! Reuses the shared rigid surface, body-load sampling and deck velocity matching.
class CBMC_DeckCargoCheck : CBMC_SpringScaleCheck
{
	protected IEntity m_Cargo;
	protected vector m_CargoHoldStart;
	protected bool m_bHoldStarted;
	protected float m_fCargoLoadFraction;
	protected int m_iCargoLoadSamples;
	protected int m_iCargoSupportedSamples;
	protected float m_fCargoMinimumShipSpeed = 1000;
	protected float m_fCargoNextLog;
	protected SCR_CameraBase m_CargoCamera;

	override protected bool ReadCheckArguments()
	{
		if (!super.ReadCheckArguments()) return false;
		if (!m_bSharedVehicles || !m_bVelocityMatchTrial || m_sSupport != "rigid")
		{
			Fail("cargo_requires_rigid_surface_and_velocity_matching");
			return false;
		}
		return true;
	}

	override protected void Begin()
	{
		super.Begin();
		if (m_bFinished) return;
		m_Cargo = m_World.FindEntityByName("CBM_Deck_Cargo");
		if (!m_Cargo || !m_Cargo.GetPhysics()) { Fail("cargo_fixture_missing"); return; }
		Physics body = m_Cargo.GetPhysics();
		Case("cargo_dynamic_body", body.IsDynamic() && body.GetMass() > 0, string.Format("dynamic=%1 mass=%2", body.IsDynamic(), body.GetMass()));
		if (!body.IsDynamic() || body.GetMass() <= 0) { Fail("cargo_requires_dynamic_physics"); return; }
		Case("cargo_no_vehicle_simulation", !m_Cargo.FindComponent(VehicleBaseSimulation), "ordinary_container_rigid_body");
		Case("cargo_no_deck_car", !m_World.FindEntityByName("CBM_Deck_Ural") && !m_World.FindEntityByName("CBM_Deck_Car"), "wheeled_fixture_removed");
		vector frame[4], minimum, maximum;
		m_Plates[2].GetTransform(frame);
		m_Cargo.GetBounds(minimum, maximum);
		frame[3] = m_Plates[2].CoordToParent(Vector(0, 0.425 - minimum[1], 0));
		// One setup placement, followed entirely by native physics and velocity matching.
		m_Cargo.SetTransform(frame);
		body.SetVelocity(m_Boat.GetPhysics().GetVelocityAt(frame[3]));
		body.SetActive(ActiveState.ALWAYS_ACTIVE);
		m_FleetFixtures.Insert(m_Cargo);
		m_DeckArea.TrackBody(m_Cargo);
		if (!m_DeckArea.Find(m_Cargo)) { Fail("cargo_measurement_registration"); return; }
		m_sPhase = "cargo_settling";
		if (System.IsCLIParam("cbmcProbeLocalPilot"))
		{
			EntitySpawnParams cameraParams = new EntitySpawnParams();
			cameraParams.TransformMode = ETransformMode.WORLD;
			m_CargoCamera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, m_World, cameraParams));
			if (m_CargoCamera)
			{
				m_CargoCamera.SetFarPlane(5000);
				m_CargoCamera.SetFOVDegree(55);
			}
		}
		Log(string.Format("event=cargo_setup mass=%1 local=%2 coefficient=%3", body.GetMass(), m_Plates[2].CoordToLocal(m_Cargo.GetOrigin()), m_fVelocityMatch));
	}

	override protected void Update(float t, float timeSlice)
	{
		if (!m_Cargo || !m_Cargo.GetPhysics()) { Fail("cargo_body_lost"); return; }
		if (m_CargoCamera)
		{
			vector camera[4];
			vector position = m_Plates[2].CoordToParent("-12 7 -14");
			vector aim = m_Cargo.GetOrigin() + m_Plates[2].GetTransformAxis(1) * 1.3;
			Math3D.DirectionAndUpMatrix((aim - position).Normalized(), vector.Up, camera);
			camera[3] = position;
			m_CargoCamera.SetWorldTransform(camera);
			CameraManager cameras = GetGame().GetCameraManager();
			if (cameras.CurrentCamera() != m_CargoCamera) cameras.SetCamera(m_CargoCamera);
		}
		vector local = m_Plates[2].CoordToLocal(m_Cargo.GetOrigin());
		if (Math.AbsFloat(local[0]) > 13 || Math.AbsFloat(local[2]) > 40 || local[1] < -2 || local[1] > 5)
		{
			Case("cargo_stays_on_surface", false, string.Format("t=%1 local=%2", t, local));
			Finish();
			return;
		}
		if (t >= 30 && !m_bHoldStarted)
		{
			m_bHoldStarted = true;
			m_CargoHoldStart = local;
			m_sPhase = "cargo_underway";
		}
		if (m_bHoldStarted) m_fCargoMinimumShipSpeed = Math.Min(m_fCargoMinimumShipSpeed, m_Boat.GetPhysics().GetVelocity().Length());
		CBM_DeckLoadReading reading = m_DeckArea.Find(m_Cargo);
		if (t >= m_fCargoNextLog && reading)
		{
			m_fCargoNextLog = t + 2;
			Log(string.Format("event=cargo_state t=%1 local=%2 load_N=%3 supported=%4 ship_speed=%5", t, local, reading.LoadN, reading.HasDeckContact, m_Boat.GetPhysics().GetVelocity().Length()));
		}
		if (t < 45) return;
		float fraction;
		if (m_iCargoLoadSamples > 0) fraction = m_fCargoLoadFraction / m_iCargoLoadSamples;
		Case("cargo_measured_weight", m_iCargoLoadSamples > 100 && Math.AbsFloat(fraction - 1) < 0.2, string.Format("weight_fraction=%1 samples=%2", fraction, m_iCargoLoadSamples));
		Case("cargo_deck_support", m_iCargoSupportedSamples > m_iCargoLoadSamples * 0.95, string.Format("supported=%1 samples=%2", m_iCargoSupportedSamples, m_iCargoLoadSamples));
		Case("cargo_underway", m_bHoldStarted && m_fCargoMinimumShipSpeed > 2, string.Format("minimum_ship_speed=%1", m_fCargoMinimumShipSpeed));
		Case("cargo_stays_on_surface", true, string.Format("local=%1", local));
		Case("cargo_holds_position", m_bHoldStarted && vector.Distance(local, m_CargoHoldStart) < 0.5, string.Format("drift_m=%1 seconds=15", vector.Distance(local, m_CargoHoldStart)));
		Case("cargo_unattached", !m_Cargo.GetParent(), "container_has_no_parent_or_joint");
		CheckVelocityMatch();
		Finish();
	}

	override void Sample(float dt)
	{
		if (m_bFinished || !m_Cargo || !m_DeckArea) return;
		m_iVelocityMatchSequence++;
		m_iPostSequence = m_iVelocityMatchSequence;
		m_iSteps++;
		float t = m_World.GetWorldTime() / 1000 - m_fBegin;
		SampleSharedVehicles(t, dt, m_Plates[2].GetTransformAxis(1));
		CBM_DeckLoadReading reading = m_DeckArea.Find(m_Cargo);
		if (reading && reading.Valid && t >= 10)
		{
			m_fCargoLoadFraction += reading.WeightFraction;
			m_iCargoLoadSamples++;
			if (reading.HasDeckContact) m_iCargoSupportedSamples++;
		}
	}

	override protected void End()
	{
		if (m_CargoCamera)
		{
			GetGame().GetCameraManager().SetCamera(null);
			SCR_EntityHelper.DeleteEntityAndChildren(m_CargoCamera);
			m_CargoCamera = null;
		}
		super.End();
	}
}
