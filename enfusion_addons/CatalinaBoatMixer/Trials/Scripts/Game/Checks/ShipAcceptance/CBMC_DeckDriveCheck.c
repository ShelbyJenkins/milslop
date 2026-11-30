//! The Workbench-selected Drive acceptance check. A configured car with a seated
//! pilot is set down on the flight deck of the ship at rest in the free-drive world. The ship gets
//! under way to the config's cruise speed and holds it; the parked car must keep its place. The
//! pilot then drives forward along the deck, brakes, and the car must stand again. The pilot then
//! creeps it along the deck, and the deck must not lock it again while it moves. Switching the
//! carry off at cruise is the control: the native solver takes the ship's speed for the car's own,
//! brakes it to rest in the world and the deck runs out from under it.
class CBMC_DeckDriveCheck : CBMC_Check
{
	protected static CBMC_DeckDriveCheck s_Active;
	static const float SETTLE_SECONDS = 8;
	static const float SETTLE_JUDGE_SECONDS = 2;
	static const float CRUISE_TIMEOUT_SECONDS = 60;
	static const float PARKED_SECONDS = 15;
	static const float DRIVE_SECONDS = 6;
	static const float BRAKE_SECONDS = 4;
	static const float STOPPED_SECONDS = 8;
	//! A piloted Cessna crept along the Adelaide's deck this fast under power while the deck kept
	//! locking it again.
	static const float CREEP_SPEED = 0.09;
	static const float CREEP_SECONDS = 20;
	//! Pedal per m/s of speed error while the pilot holds the creep.
	static const float CREEP_THROTTLE_GAIN = 5;
	static const float CREEP_BRAKE_GAIN = 10;
	static const float CONTROL_SECONDS = 10;
	static const float DROP_HEIGHT = 0.3;

	protected vector m_vPoint;
	protected float m_fCruiseSpeed;

	protected Vehicle m_Vehicle;
	protected VehicleWheeledSimulation m_Car;
	protected CarControllerComponent m_Controller;
	protected ChimeraCharacter m_Pilot;
	protected CBM_FlightDeckComponent m_Deck;
	protected ref FileHandle m_Data;

	protected string m_sPhase = "settle";
	protected float m_fPhaseStart;
	protected float m_fPhaseEnd = SETTLE_SECONDS;
	protected vector m_vPhaseStartLocal;
	protected int m_iPhaseSamples;
	protected int m_iPhaseCarriedSamples;
	protected int m_iPhaseContactSamples;
	protected float m_fPhaseRelativeSum;
	protected float m_fPhaseRpmSum;
	protected float m_fPhaseSlipSum;
	protected float m_fPhaseMaxDrift;
	protected float m_fPhaseMaxForward;
	protected int m_iPhaseRelocks;
	protected bool m_bWasLocked;
	protected float m_fMinimumShipSpeed = 1000;
	protected bool m_bSettleBaselineTaken;
	protected bool m_bSeated;
	protected bool m_bLeftDeck;
	protected bool m_bCruising;

	protected float m_fThrottle;
	protected float m_fBrake = 1;
	protected int m_iGear = 1;

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		CBM_DeckTestComponent settings = DeckSettings();
		if (!settings || settings.m_eCheck != CBM_DeckAcceptance.DRIVE)
		{
			Fail("select_drive_on_deck_test_in_workbench");
			return false;
		}
		m_vPoint = settings.m_vDrivePoint;
		m_fCruiseSpeed = settings.m_fDriveSpeed;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		m_Deck = CBM_FlightDeckComponent.Cast(m_Boat.FindComponent(CBM_FlightDeckComponent));
		if (!m_Deck)
		{
			Fail("flight_deck_component_missing");
			return;
		}

		CBM_FlightDeckComponent.SetCarryDisabled(false);
		ResourceName prefab = DeckSettings().m_sDriveVehicle;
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

		m_Vehicle.SetName("CBMC_DeckDriveCar");
		m_Car = VehicleWheeledSimulation.Cast(m_Vehicle.FindComponent(VehicleWheeledSimulation));
		m_Controller = CarControllerComponent.Cast(m_Vehicle.GetVehicleController());
		if (!m_Car || !m_Controller)
		{
			Fail("no_wheeled_simulation");
			return;
		}

		vector mins, maxs;
		m_Vehicle.GetBounds(mins, maxs);
		vector target[4];
		m_Boat.GetTransform(target);
		target[3] = m_Boat.CoordToParent(m_vPoint + Vector(0, DROP_HEIGHT - mins[1], 0));
		Physics physics = m_Vehicle.GetPhysics();
		physics.SetVelocity(m_Boat.GetPhysics().GetVelocityAt(target[3]));
		physics.SetAngularVelocity(vector.Zero);
		m_Vehicle.SetTransform(target);
		m_Controller.SetPersistentHandBrake(true);

		m_Pilot = ChimeraCharacter.Cast(SpawnCharacter(m_vPoint + Vector(3, 0, 0)));
		if (!m_Pilot)
			return;

		m_Data = FileIO.OpenFile("$profile:deck-drive.csv", FileMode.WRITE);
		if (!m_Data)
		{
			Fail("measurement_file");
			return;
		}

		m_Data.WriteLine("t,phase,ship_speed,carried,relative_deck_speed,local_x,local_y,local_z,mean_abs_rpm,mean_abs_slip,contacts,engine_on,throttle,gear,speed_forward");
		m_vPhaseStartLocal = m_Boat.CoordToLocal(m_Vehicle.GetOrigin());
		s_Active = this;
		Log(string.Format("event=deck_drive_setup point=%1 cruise_speed=%2 local=%3 mass=%4", m_vPoint, m_fCruiseSpeed, m_vPhaseStartLocal, physics.GetMass()));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (!m_Vehicle || !m_Vehicle.GetPhysics())
		{
			Fail("vehicle_missing");
			return;
		}

		SeatPilot(t);
		vector local = m_Boat.CoordToLocal(m_Vehicle.GetOrigin());
		bool aboard = DeckSettings().IsAboard(local);
		if (!aboard && !m_bLeftDeck)
		{
			m_bLeftDeck = true;
			Log(string.Format("event=deck_drive_left_deck phase=%1 t=%2 local=%3 ship_speed=%4", m_sPhase, t.ToString(-1, 2), local, ShipSpeed().ToString(-1, 2)));
			if (m_sPhase != "control")
			{
				Case("stays_aboard", false, string.Format("phase=%1 local=%2", m_sPhase, local));
				Finish();
				return;
			}

			m_fPhaseEnd = t;
		}

		if (m_sPhase == "settle" && !m_bSettleBaselineTaken && t >= SETTLE_SECONDS - SETTLE_JUDGE_SECONDS)
		{
			m_bSettleBaselineTaken = true;
			ResetPhaseSums(local);
		}

		if (m_sPhase == "accelerate")
		{
			if (ShipSpeed() >= m_fCruiseSpeed)
			{
				m_bCruising = true;
				m_fPhaseEnd = t;
			}
			else if (t - m_fPhaseStart > CRUISE_TIMEOUT_SECONDS)
			{
				Case("reaches_cruise", false, string.Format("ship_speed=%1 seconds=%2", ShipSpeed().ToString(-1, 2), CRUISE_TIMEOUT_SECONDS));
				Finish();
				return;
			}
		}

		if (m_bCruising)
		{
			// Hold the cruise speed, as the deck hierarchy world's helm does.
			m_Helm.SetThrottle(Math.Clamp((m_fCruiseSpeed - ShipSpeed()) * 0.35, -1, 1));
			m_fMinimumShipSpeed = Math.Min(m_fMinimumShipSpeed, ShipSpeed());
		}

		Sample(t, local);
		if (t >= m_fPhaseEnd)
		{
			ClosePhase(t, local);
			if (m_bFinished)
				return;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Refresh controls before every native vehicle step, including steps between rendered frames.
	static void BeforeVehicleSystems(BaseWorld world)
	{
		if (s_Active && s_Active.m_World == world && !s_Active.m_bFinished)
			s_Active.Drive();
	}

	//------------------------------------------------------------------------------------------------
	protected void SeatPilot(float t)
	{
		if (m_bSeated || !m_Pilot || t < 1)
			return;

		BaseCompartmentSlot slot = m_Vehicle.GetVehicleController().GetPilotCompartmentSlot();
		SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Pilot.GetCompartmentAccessComponent());
		if (slot && slot.GetOccupant() == m_Pilot)
		{
			m_bSeated = true;
			Log(string.Format("event=deck_drive_seated t=%1", t.ToString(-1, 2)));
			return;
		}

		if (slot && access && t < 4)
			access.GetInVehicle(m_Vehicle, slot, true, slot.PickDoorIndexForPoint(m_Pilot.GetOrigin()), ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
	}

	//------------------------------------------------------------------------------------------------
	//! Apply both pilot and simulation inputs before the native vehicle systems consume them.
	protected void Drive()
	{
		if (m_sPhase == "creep")
			HoldCreepSpeed();

		m_Controller.SetPersistentHandBrake(m_fBrake > 0.5);
		if (m_Pilot && m_bSeated)
		{
			CharacterInputContext input = m_Pilot.GetCharacterController().GetInputContext();
			if (input)
			{
				input.SetVehicleThrottle(m_fThrottle);
				input.SetVehicleBrake(m_fBrake);
				input.SetVehicleClutch(0);
				input.SetVehicleSteering(0);
			}
		}

		if (m_fThrottle > 0 && !m_Car.EngineIsOn())
			m_Car.EngineStart();

		m_Car.SetThrottle(m_fThrottle);
		m_Car.SetBreak(m_fBrake, m_fBrake > 0.5);
		m_Car.SetSteering(0);
		m_Car.SetClutch(1);
		if (m_Car.GetGear() != m_iGear)
			m_Car.SetGear(m_iGear);
	}

	//------------------------------------------------------------------------------------------------
	//! The pilot's throttle and brake hold the car's speed along its heading against the deck at
	//! CREEP_SPEED.
	protected void HoldCreepSpeed()
	{
		Physics physics = m_Vehicle.GetPhysics();
		vector center = m_Vehicle.CoordToParent(physics.GetCenterOfMass());
		vector relative = physics.GetVelocity() + m_Deck.GetAppliedShift(m_Vehicle) - m_Boat.GetPhysics().GetVelocityAt(center);
		float error = CREEP_SPEED - vector.Dot(relative, m_Vehicle.GetTransformAxis(2));
		m_fThrottle = Math.Clamp(error * CREEP_THROTTLE_GAIN, 0, 1);
		m_fBrake = Math.Clamp(-error * CREEP_BRAKE_GAIN, 0, 1);
	}

	//------------------------------------------------------------------------------------------------
	protected float ShipSpeed()
	{
		return m_Boat.GetPhysics().GetVelocity().Length();
	}

	//------------------------------------------------------------------------------------------------
	protected void ClosePhase(float t, vector local)
	{
		float drift = vector.Distance(local, m_vPhaseStartLocal);
		float forward = local[2] - m_vPhaseStartLocal[2];
		float meanRelative, meanRpm, meanSlip;
		if (m_iPhaseSamples > 0)
		{
			meanRelative = m_fPhaseRelativeSum / m_iPhaseSamples;
			meanRpm = m_fPhaseRpmSum / m_iPhaseSamples;
			meanSlip = m_fPhaseSlipSum / m_iPhaseSamples;
		}

		Log(string.Format("event=deck_drive_phase phase=%1 t=%2 seconds=%3 samples=%4 carried_samples=%5 ship_speed=%6 drift=%7 forward=%8 max_drift=%9", m_sPhase, t.ToString(-1, 2), (t - m_fPhaseStart).ToString(-1, 2), m_iPhaseSamples, m_iPhaseCarriedSamples, ShipSpeed().ToString(-1, 2), drift.ToString(-1, 4), forward.ToString(-1, 3), m_fPhaseMaxDrift.ToString(-1, 4)));
		string details = string.Format("seconds=%1 ship_speed=%2 drift_m=%3 max_drift_m=%4 forward_m=%5 mean_relative_speed=%6 mean_abs_rpm=%7 mean_abs_slip=%8 carried_samples=%9", (t - m_fPhaseStart).ToString(-1, 2), ShipSpeed().ToString(-1, 2), drift.ToString(-1, 4), m_fPhaseMaxDrift.ToString(-1, 4), forward.ToString(-1, 3), meanRelative.ToString(-1, 4), meanRpm.ToString(-1, 1), meanSlip.ToString(-1, 4), m_iPhaseCarriedSamples);
		details += string.Format(" samples=%1 contact_samples=%2 seated=%3 engine_on=%4", m_iPhaseSamples, m_iPhaseContactSamples, m_bSeated, m_Car.EngineIsOn());
		string next;
		float seconds;
		switch (m_sPhase)
		{
			case "settle":
			{
				Case("settled_on_deck", m_iPhaseSamples > 20 && m_iPhaseContactSamples == m_iPhaseSamples && meanRelative < 0.1, details);
				Case("pilot_seated", m_bSeated, details);
				Case("deck_carries_car", m_iPhaseCarriedSamples == m_iPhaseSamples, details);
				m_Helm.SetHandling(3);
				if (!m_Helm.StartEngine())
				{
					Fail("ship_engine_start");
					return;
				}

				m_Helm.SetThrottle(1);
				next = "accelerate";
				seconds = CRUISE_TIMEOUT_SECONDS + 1;
				break;
			}
			case "accelerate":
			{
				Case("reaches_cruise", ShipSpeed() >= m_fCruiseSpeed, details);
				Case("parked_through_acceleration", m_fPhaseMaxDrift < 0.5, details);
				next = "parked";
				seconds = PARKED_SECONDS;
				break;
			}
			case "parked":
			{
				Case("underway", m_fMinimumShipSpeed >= 0.8 * m_fCruiseSpeed, details + string.Format(" minimum_ship_speed=%1", m_fMinimumShipSpeed.ToString(-1, 2)));
				Case("parked_holds_position", m_iPhaseSamples > 60 && m_fPhaseMaxDrift < 0.25, details);
				Case("parked_solver_sees_rest", meanSlip < 0.1 && meanRelative < 0.5 && m_iPhaseContactSamples == m_iPhaseSamples, details);
				next = "drive";
				seconds = DRIVE_SECONDS;
				break;
			}
			case "drive":
			{
				Case("drive_moves_forward", forward > 5, details);
				Case("drive_wheels_roll", meanRpm > 50, details);
				Case("drive_keeps_lane", Math.AbsFloat(local[0] - m_vPhaseStartLocal[0]) < 3, details);
				next = "brake";
				seconds = BRAKE_SECONDS;
				break;
			}
			case "brake":
			{
				Case("brake_stops_on_deck", meanRelative < 3 && m_iPhaseContactSamples > m_iPhaseSamples * 0.9, details);
				next = "stopped";
				seconds = STOPPED_SECONDS;
				break;
			}
			case "stopped":
			{
				Case("stopped_holds_position", m_iPhaseSamples > 30 && m_fPhaseMaxDrift < 0.25, details);
				Case("stays_aboard", !m_bLeftDeck, details);
				next = "creep";
				seconds = CREEP_SECONDS;
				break;
			}
			case "creep":
			{
				string creep = string.Format(" relocks=%1 creep_speed=%2", m_iPhaseRelocks, CREEP_SPEED);
				Case("creep_crosses_deck", forward > 0.9 * CREEP_SPEED * CREEP_SECONDS, details + creep);
				Case("creep_not_locked_again", m_iPhaseRelocks == 0, details + creep);
				CBM_FlightDeckComponent.SetCarryDisabled(true);
				next = "control";
				seconds = CONTROL_SECONDS;
				break;
			}
			case "control":
			{
				Case("control_uncarried_slides", m_bLeftDeck || drift > 1, details + string.Format(" left_deck=%1", m_bLeftDeck));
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
		m_fThrottle = 0;
		m_fBrake = 1;
		m_iGear = 1;
		if (phase == "drive")
		{
			m_fThrottle = 0.5;
			m_fBrake = 0;
			m_iGear = 2;
		}
		else if (phase == "creep")
			m_iGear = 2;

		Log(string.Format("event=stage check=deck-drive stage=%1 t=%2 ship_speed=%3 local=%4 throttle=%5 brake=%6", phase, t.ToString(-1, 2), ShipSpeed().ToString(-1, 2), local, m_fThrottle, m_fBrake));
	}

	//------------------------------------------------------------------------------------------------
	protected void ResetPhaseSums(vector local)
	{
		m_vPhaseStartLocal = local;
		m_iPhaseSamples = 0;
		m_iPhaseCarriedSamples = 0;
		m_iPhaseContactSamples = 0;
		m_fPhaseRelativeSum = 0;
		m_fPhaseRpmSum = 0;
		m_fPhaseSlipSum = 0;
		m_fPhaseMaxDrift = 0;
		m_fPhaseMaxForward = 0;
		m_iPhaseRelocks = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Once a frame. Between steps a carried car's velocity reads deck-relative; the deck's applied
	//! shift gives the true velocity back.
	protected void Sample(float t, vector local)
	{
		Physics physics = m_Vehicle.GetPhysics();
		vector velocity = physics.GetVelocity() + m_Deck.GetAppliedShift(m_Vehicle);
		vector center = m_Vehicle.CoordToParent(physics.GetCenterOfMass());
		vector relativeVelocity = velocity - m_Boat.GetPhysics().GetVelocityAt(center);
		vector ship[4];
		m_Boat.GetTransform(ship);
		float relative = Vector(vector.Dot(relativeVelocity, ship[0]), 0, vector.Dot(relativeVelocity, ship[2])).Length();
		float speedForward = vector.Dot(relativeVelocity, ship[2]);
		bool carried = m_Deck.IsCarrying(m_Vehicle);
		int wheels = m_Car.WheelCount();
		float rpm, slip;
		int contacts;
		for (int wheel = 0; wheel < wheels; wheel++)
		{
			rpm += Math.AbsFloat(m_Car.WheelGetRPM(wheel));
			slip += Math.AbsFloat(m_Car.WheelGetLongitudinalSlip(wheel));
			if (m_Car.WheelHasContact(wheel))
				contacts++;
		}

		if (wheels > 0)
		{
			rpm /= wheels;
			slip /= wheels;
		}

		bool locked = m_Deck.IsLocked(m_Vehicle);
		if (locked && !m_bWasLocked)
			m_iPhaseRelocks++;

		m_bWasLocked = locked;
		m_iPhaseSamples++;
		if (carried)
			m_iPhaseCarriedSamples++;
		if (contacts == wheels)
			m_iPhaseContactSamples++;

		m_fPhaseRelativeSum += relative;
		m_fPhaseRpmSum += rpm;
		m_fPhaseSlipSum += slip;
		m_fPhaseMaxDrift = Math.Max(m_fPhaseMaxDrift, vector.Distance(local, m_vPhaseStartLocal));
		if (!m_Data)
			return;

		string row = string.Format("%1,%2,%3,%4,%5,", t.ToString(-1, 3), m_sPhase, ShipSpeed().ToString(-1, 3), carried, relative.ToString(-1, 4));
		row += local[0].ToString(-1, 3) + "," + local[1].ToString(-1, 3) + "," + local[2].ToString(-1, 3) + ",";
		row += string.Format("%1,%2,%3,%4,%5,%6,%7", rpm.ToString(-1, 2), slip.ToString(-1, 4), contacts, m_Car.EngineIsOn(), m_Car.GetThrottle().ToString(-1, 2), m_Car.GetGear(), speedForward.ToString(-1, 3));
		m_Data.WriteLine(row);
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		s_Active = null;
		CBM_FlightDeckComponent.SetCarryDisabled(false);
		if (m_Data)
		{
			m_Data.Close();
			m_Data = null;
		}

		if (m_Pilot)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Pilot);

		if (m_Vehicle)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Vehicle);

		super.End();
	}
}

//! Core orders this system before vehicle simulation; keep the test driver on that same point.
modded class FuelConsumptionSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		super.OnUpdatePoint(args);
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
			CBMC_DeckDriveCheck.BeforeVehicleSystems(GetWorld());
	}
}
