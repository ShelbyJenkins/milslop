//! Diagnostic only: -cbmCheck deck-frame. The wheel-frame shift on the real moving deck. A
//! handbraked M151 is set down on the ship's flight deck at rest. The ship then gets under way
//! and cruises with the car shifted into the deck's frame: after every step the ship's velocity
//! at the car's centre of mass is subtracted from the car's velocity, and it is added back before
//! the next step's vehicle systems run, so the native wheel solver sees a car at rest on a deck
//! that moves with it. The car's drift in the ship's frame over the cruise is the result. Removing
//! the shift at cruise is the control: the solver then sees the ship's speed as the car's own and
//! brakes the car to rest in the world, which carries it off the deck.
class CBMC_DeckFrameCheck : CBMC_Check
{
	static const float SETTLE_SECONDS = 5;
	static const float SETTLE_JUDGE_SECONDS = 2;
	static const float CRUISE_TIMEOUT_SECONDS = 60;
	static const float CONTROL_SECONDS = 10;
	static const float DROP_HEIGHT = 0.3;

	protected static CBMC_DeckFrameCheck s_Active;

	protected vector m_vPoint;
	protected float m_fCruiseSpeed;
	protected float m_fHoldSeconds;

	protected Vehicle m_Vehicle;
	protected VehicleWheeledSimulation m_Car;
	protected CarControllerComponent m_Controller;
	protected ref FileHandle m_Data;

	protected vector m_vShift;
	protected bool m_bShiftWanted;
	protected bool m_bShiftApplied;
	protected int m_iShiftApplications;
	protected int m_iShiftRestores;
	protected int m_iSteps;

	protected string m_sPhase = "settle";
	protected float m_fPhaseStart;
	protected float m_fPhaseEnd = SETTLE_SECONDS;
	protected vector m_vPhaseStartLocal;
	protected int m_iPhaseSamples;
	protected float m_fPhaseRelativeSum;
	protected float m_fPhaseSlipSum;
	protected float m_fPhaseRpmSum;
	protected float m_fPhaseForceSum;
	protected float m_fPhaseMaxDrift;
	protected int m_iPhaseContactSamples;
	protected float m_fMinimumShipSpeed = 1000;
	protected bool m_bLeftDeck;
	protected bool m_bSettleBaselineTaken;

	//------------------------------------------------------------------------------------------------
	static bool IsSelected()
	{
		string name;
		return System.GetCLIParam("cbmCheck", name) && name == "deck-frame";
	}

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		string text;
		if (!RequireArgument("cbmcDeckFramePoint", text))
			return false;

		m_vPoint = ParseVector(text);
		if (!RequireArgument("cbmcDeckFrameCruiseSpeed", text))
			return false;

		m_fCruiseSpeed = text.ToFloat();
		if (!RequireArgument("cbmcDeckFrameHoldSeconds", text))
			return false;

		m_fHoldSeconds = text.ToFloat();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		// This diagnostic writes its own shift; the production deck carry would double it.
		CBM_FlightDeckComponent.SetCarryDisabled(true);
		ResourceName prefab = "{F649585ABB3706C4}Prefabs/Vehicles/Wheeled/M151A2/M151A2.et";
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Boat.GetTransform(params.Transform);
		params.Transform[3] = m_Boat.CoordToParent(m_vPoint + Vector(0, 2, 0));
		m_Vehicle = Vehicle.Cast(GetGame().SpawnEntityPrefab(Resource.Load(prefab), m_World, params));
		if (!m_Vehicle || !m_Vehicle.GetPhysics())
		{
			Fail("vehicle_spawn");
			return;
		}

		m_Vehicle.SetName("CBMC_DeckFrameCar");
		m_Car = VehicleWheeledSimulation.Cast(m_Vehicle.FindComponent(VehicleWheeledSimulation));
		m_Controller = CarControllerComponent.Cast(m_Vehicle.GetVehicleController());
		if (!m_Car || !m_Controller)
		{
			Fail("no_wheeled_simulation");
			return;
		}

		// Set the car down with its lowest point DROP_HEIGHT above the deck point, facing forward.
		vector mins, maxs;
		m_Vehicle.GetBounds(mins, maxs);
		vector target[4];
		m_Boat.GetTransform(target);
		target[3] = m_Boat.CoordToParent(m_vPoint + Vector(0, DROP_HEIGHT - mins[1], 0));
		Physics physics = m_Vehicle.GetPhysics();
		physics.SetVelocity(m_Boat.GetPhysics().GetVelocityAt(target[3]));
		physics.SetAngularVelocity(vector.Zero);
		m_Vehicle.SetTransform(target);
		physics.SetActive(ActiveState.ALWAYS_ACTIVE);
		m_Controller.SetPersistentHandBrake(true);
		m_Car.SetBreak(1, true);

		m_Data = FileIO.OpenFile("$profile:deck-frame.csv", FileMode.WRITE);
		if (!m_Data)
		{
			Fail("measurement_file");
			return;
		}

		m_Data.WriteLine("step,t,phase,shift_wanted,ship_speed,speed,relative_deck_speed,seen_speed,relative_forward,relative_right,relative_up,ship_yaw_rate,local_x,local_y,local_z,mean_abs_rpm,mean_abs_slip,contacts,force_forward,force_up,ship_pitch,ship_roll");
		m_Vehicle.SetEventMask(EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
		m_vPhaseStartLocal = m_Boat.CoordToLocal(m_Vehicle.GetOrigin());
		s_Active = this;
		Log(string.Format("event=deck_frame_setup point=%1 cruise_speed=%2 hold=%3 local=%4 wheels=%5 mass=%6 ship_mass=%7", m_vPoint, m_fCruiseSpeed, m_fHoldSeconds, m_vPhaseStartLocal, m_Car.WheelCount(), physics.GetMass(), m_Boat.GetPhysics().GetMass()));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (!m_Vehicle || !m_Vehicle.GetPhysics())
		{
			Fail("vehicle_missing");
			return;
		}

		vector local = m_Boat.CoordToLocal(m_Vehicle.GetOrigin());
		bool aboard = Math.AbsFloat(local[0]) < 20 && Math.AbsFloat(local[2]) < 130 && local[1] > m_vPoint[1] - 5 && local[1] < m_vPoint[1] + 20;
		if (!aboard && !m_bLeftDeck)
		{
			m_bLeftDeck = true;
			Log(string.Format("event=deck_frame_left_deck phase=%1 t=%2 local=%3 ship_speed=%4", m_sPhase, t.ToString(-1, 2), local, m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 2)));
			if (m_sPhase != "control")
			{
				Case("shift_stays_aboard", false, string.Format("phase=%1 local=%2", m_sPhase, local));
				Finish();
				return;
			}

			// The control has shown its outcome; close it now rather than follow the car into the sea.
			m_fPhaseEnd = t;
		}

		// The car drops onto the deck and its suspension settles in the first seconds; the settle
		// phase is judged from the baseline taken after them.
		if (m_sPhase == "settle" && !m_bSettleBaselineTaken && t >= SETTLE_SECONDS - SETTLE_JUDGE_SECONDS)
		{
			m_bSettleBaselineTaken = true;
			ResetPhaseSums(local);
		}

		if (m_sPhase == "shift_accelerate")
		{
			float shipSpeed = m_Boat.GetPhysics().GetVelocity().Length();
			if (shipSpeed >= m_fCruiseSpeed)
				m_fPhaseEnd = t;
			else if (t - m_fPhaseStart > CRUISE_TIMEOUT_SECONDS)
			{
				Case("shift_reaches_cruise", false, string.Format("ship_speed=%1 seconds=%2", shipSpeed.ToString(-1, 2), CRUISE_TIMEOUT_SECONDS));
				Finish();
				return;
			}
		}

		if (m_sPhase == "shift_hold")
			m_fMinimumShipSpeed = Math.Min(m_fMinimumShipSpeed, m_Boat.GetPhysics().GetVelocity().Length());

		if (t >= m_fPhaseEnd)
		{
			ClosePhase(t, local);
			if (m_bFinished)
				return;
		}

		m_Controller.SetPersistentHandBrake(true);
		m_Car.SetBreak(1, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void ClosePhase(float t, vector local)
	{
		float drift = vector.Distance(local, m_vPhaseStartLocal);
		float meanRelative, meanSlip, meanRpm, meanForce;
		if (m_iPhaseSamples > 0)
		{
			meanRelative = m_fPhaseRelativeSum / m_iPhaseSamples;
			meanSlip = m_fPhaseSlipSum / m_iPhaseSamples;
			meanRpm = m_fPhaseRpmSum / m_iPhaseSamples;
			meanForce = m_fPhaseForceSum / m_iPhaseSamples;
		}

		float shipSpeed = m_Boat.GetPhysics().GetVelocity().Length();
		Log(string.Format("event=deck_frame_phase phase=%1 t=%2 seconds=%3 samples=%4 ship_speed=%5 drift=%6 max_drift=%7 start_local=%8 end_local=%9", m_sPhase, t.ToString(-1, 2), (t - m_fPhaseStart).ToString(-1, 2), m_iPhaseSamples, shipSpeed.ToString(-1, 2), drift.ToString(-1, 4), m_fPhaseMaxDrift.ToString(-1, 4), m_vPhaseStartLocal, local));
		Log(string.Format("event=deck_frame_phase_wheels phase=%1 mean_relative_speed=%2 mean_abs_slip=%3 mean_abs_rpm=%4 mean_force_forward=%5 contact_samples=%6 shift_applications=%7 shift_restores=%8", m_sPhase, meanRelative.ToString(-1, 4), meanSlip.ToString(-1, 4), meanRpm.ToString(-1, 2), meanForce.ToString(-1, 1), m_iPhaseContactSamples, m_iShiftApplications, m_iShiftRestores));
		string details = string.Format("seconds=%1 ship_speed=%2 drift_m=%3 max_drift_m=%4 mean_relative_speed=%5 mean_abs_slip=%6 mean_abs_rpm=%7 contact_samples=%8 samples=%9", (t - m_fPhaseStart).ToString(-1, 2), shipSpeed.ToString(-1, 2), drift.ToString(-1, 4), m_fPhaseMaxDrift.ToString(-1, 4), meanRelative.ToString(-1, 4), meanSlip.ToString(-1, 4), meanRpm.ToString(-1, 2), m_iPhaseContactSamples, m_iPhaseSamples);
		string next;
		float seconds;
		switch (m_sPhase)
		{
			case "settle":
			{
				Case("settled_on_deck", m_iPhaseSamples > 30 && m_iPhaseContactSamples > m_iPhaseSamples / 2 && meanRelative < 0.1, details);
				m_Helm.SetHandling(3);
				if (!m_Helm.StartEngine())
				{
					Fail("ship_engine_start");
					return;
				}

				m_Helm.SetThrottle(1);
				next = "shift_accelerate";
				seconds = CRUISE_TIMEOUT_SECONDS + 1;
				break;
			}
			case "shift_accelerate":
			{
				Case("shift_reaches_cruise", shipSpeed >= m_fCruiseSpeed, details);
				Case("shift_holds_through_acceleration", drift < 0.5 && m_fPhaseMaxDrift < 0.5, details);
				next = "shift_hold";
				seconds = m_fHoldSeconds;
				break;
			}
			case "shift_hold":
			{
				Case("shift_underway", m_fMinimumShipSpeed >= 0.8 * m_fCruiseSpeed, details + string.Format(" minimum_ship_speed=%1", m_fMinimumShipSpeed.ToString(-1, 2)));
				Case("shift_holds_position", m_iPhaseSamples > 60 && drift < 0.5 && m_fPhaseMaxDrift < 0.5, details);
				Case("shift_solver_sees_rest", m_iPhaseSamples > 60 && meanSlip < 0.1 && meanRelative < 0.5 && m_iPhaseContactSamples > m_iPhaseSamples * 0.9, details);
				Case("shift_stays_aboard", !m_bLeftDeck, details);
				next = "control";
				seconds = CONTROL_SECONDS;
				break;
			}
			case "control":
			{
				// Unshifted, the solver sees the ship's speed as the car's own and brakes it toward
				// rest in the world; the deck runs out from under it.
				Case("control_unshifted_slides", m_bLeftDeck || drift > 1, details + string.Format(" left_deck=%1", m_bLeftDeck));
				Case("shift_bookkeeping", m_iShiftApplications == m_iShiftRestores && !m_bShiftApplied, string.Format("applications=%1 restores=%2 applied=%3 steps=%4", m_iShiftApplications, m_iShiftRestores, m_bShiftApplied, m_iSteps));
				m_Helm.SetThrottle(0);
				Finish();
				return;
			}
		}

		StartPhase(next, t, seconds, local);
	}

	//------------------------------------------------------------------------------------------------
	protected void StartPhase(string phase, float t, float seconds, vector local)
	{
		m_sPhase = phase;
		m_fPhaseStart = t;
		m_fPhaseEnd = t + seconds;
		ResetPhaseSums(local);
		bool shift = phase == "shift_accelerate" || phase == "shift_hold";
		if (!shift)
			RestoreShift();

		m_bShiftWanted = shift;
		Log(string.Format("event=stage check=deck-frame stage=%1 t=%2 shift=%3 ship_speed=%4 local=%5", phase, t.ToString(-1, 2), shift, m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 2), local));
	}

	//------------------------------------------------------------------------------------------------
	protected void ResetPhaseSums(vector local)
	{
		m_vPhaseStartLocal = local;
		m_iPhaseSamples = 0;
		m_fPhaseRelativeSum = 0;
		m_fPhaseSlipSum = 0;
		m_fPhaseRpmSum = 0;
		m_fPhaseForceSum = 0;
		m_fPhaseMaxDrift = 0;
		m_iPhaseContactSamples = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's velocity at the car's centre of mass, the deck's velocity under the car.
	protected vector DeckVelocity()
	{
		vector center = m_Vehicle.CoordToParent(m_Vehicle.GetPhysics().GetCenterOfMass());
		return m_Boat.GetPhysics().GetVelocityAt(center);
	}

	//------------------------------------------------------------------------------------------------
	//! The car's velocity with the shift undone, whichever side of it the caller stands.
	protected vector TrueVelocity()
	{
		vector velocity = m_Vehicle.GetPhysics().GetVelocity();
		if (m_bShiftApplied)
			velocity += m_vShift;

		return velocity;
	}

	//------------------------------------------------------------------------------------------------
	//! After the step: subtract the deck's velocity, read fresh, and keep it for the restore.
	void ApplyShift()
	{
		if (!m_bShiftWanted || m_bShiftApplied || !m_Vehicle || m_bFinished)
			return;

		Physics physics = m_Vehicle.GetPhysics();
		if (!physics)
			return;

		m_vShift = DeckVelocity();
		physics.SetVelocity(physics.GetVelocity() - m_vShift);
		m_bShiftApplied = true;
		m_iShiftApplications++;
	}

	//------------------------------------------------------------------------------------------------
	void RestoreShift()
	{
		if (!m_bShiftApplied || !m_Vehicle)
			return;

		Physics physics = m_Vehicle.GetPhysics();
		if (!physics)
			return;

		physics.SetVelocity(physics.GetVelocity() + m_vShift);
		m_bShiftApplied = false;
		m_iShiftRestores++;
	}

	//------------------------------------------------------------------------------------------------
	//! The car's EntityEvent.SIMULATE: after the vehicle systems wrote their forces against the
	//! shifted velocity, before the native step integrates the true one.
	static void VehicleSimulate(IEntity owner, float dt)
	{
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Vehicle || !owner.GetPhysics())
			return;

		s_Active.RestoreShift();
		s_Active.Sample(dt);
	}

	//------------------------------------------------------------------------------------------------
	//! The car's EntityEvent.POSTSIMULATE: after the native step.
	static void VehiclePostSimulate(IEntity owner, float dt)
	{
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Vehicle)
			return;

		s_Active.ApplyShift();
	}

	//------------------------------------------------------------------------------------------------
	protected void Sample(float dt)
	{
		Physics physics = m_Vehicle.GetPhysics();
		m_iSteps++;
		vector velocity = TrueVelocity();
		vector deck = DeckVelocity();
		vector ship[4];
		m_Boat.GetTransform(ship);
		// The post-step velocity carries the step's gravity increment, g dt, which the suspension
		// takes back each step; along the deck the relative velocity is motion.
		vector relativeVelocity = velocity - deck;
		float relative = Vector(vector.Dot(relativeVelocity, ship[0]), 0, vector.Dot(relativeVelocity, ship[2])).Length();
		vector seen = velocity;
		if (m_bShiftWanted)
			seen -= deck;
		vector force = physics.GetTotalForce();
		float forceForward = vector.Dot(force, ship[2]);
		float forceUp = vector.Dot(force, ship[1]);
		int wheels = m_Car.WheelCount();
		float rpmSum, slipSum;
		int contacts;
		for (int wheel = 0; wheel < wheels; wheel++)
		{
			rpmSum += Math.AbsFloat(m_Car.WheelGetRPM(wheel));
			slipSum += Math.AbsFloat(m_Car.WheelGetLongitudinalSlip(wheel));
			if (m_Car.WheelHasContact(wheel))
				contacts++;
		}

		if (wheels > 0)
		{
			rpmSum /= wheels;
			slipSum /= wheels;
		}

		vector local = m_Boat.CoordToLocal(m_Vehicle.GetOrigin());
		m_iPhaseSamples++;
		m_fPhaseRelativeSum += relative;
		m_fPhaseSlipSum += slipSum;
		m_fPhaseRpmSum += rpmSum;
		m_fPhaseForceSum += forceForward;
		m_fPhaseMaxDrift = Math.Max(m_fPhaseMaxDrift, vector.Distance(local, m_vPhaseStartLocal));
		if (contacts == wheels)
			m_iPhaseContactSamples++;

		if (!m_Data)
			return;

		vector angles = m_Boat.GetAngles();
		string row = string.Format("%1,%2,%3,%4,", m_iSteps, (m_World.GetWorldTime() / 1000 - m_fBegin).ToString(-1, 4), m_sPhase, m_bShiftWanted);
		row += m_Boat.GetPhysics().GetVelocity().Length().ToString(-1, 4) + "," + velocity.Length().ToString(-1, 5) + "," + relative.ToString(-1, 5) + "," + seen.Length().ToString(-1, 5) + ",";
		row += vector.Dot(relativeVelocity, ship[2]).ToString(-1, 5) + "," + vector.Dot(relativeVelocity, ship[0]).ToString(-1, 5) + "," + vector.Dot(relativeVelocity, ship[1]).ToString(-1, 5) + "," + m_Boat.GetPhysics().GetAngularVelocity()[1].ToString(-1, 5) + ",";
		row += local[0].ToString(-1, 4) + "," + local[1].ToString(-1, 4) + "," + local[2].ToString(-1, 4) + ",";
		row += rpmSum.ToString(-1, 3) + "," + slipSum.ToString(-1, 5) + "," + contacts.ToString() + "," + forceForward.ToString(-1, 2) + "," + forceUp.ToString(-1, 2) + ",";
		row += angles[0].ToString(-1, 3) + "," + angles[2].ToString(-1, 3);
		m_Data.WriteLine(row);
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		RestoreShift();
		CBM_FlightDeckComponent.SetCarryDisabled(false);
		s_Active = null;
		if (m_Data)
		{
			m_Data.Close();
			m_Data = null;
		}

		if (m_Vehicle)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Vehicle);

		super.End();
	}
}
