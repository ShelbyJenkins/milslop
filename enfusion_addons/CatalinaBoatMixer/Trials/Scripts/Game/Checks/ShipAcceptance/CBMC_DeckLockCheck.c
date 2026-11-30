//! The Workbench-selected Hold acceptance check exercises production cargo joints. The
//! configured cargo container or wheeled vehicle, parked
//! with its handbrake on, is set down on the flight deck of the ship at rest in the free-drive world.
//! Once it stands, the deck must hold it with its joints through the ship's run-up to cruise and its
//! stop astern, and the engine must break a joint when a physical force needs more than its hold: a
//! sudden stop breaks it forward and a sudden start aft, a roll ramped to the extreme breaks the
//! container's sideways once gravity's pull along the deck reaches the hold, a hit along the deck
//! breaks it, a lift breaks it upward, and a push along
//! the body, ramped from zero, breaks it once it reaches the hold along the body: the friction hold
//! for the container, the rolling hold for the vehicle, its brakes off. After every break the body
//! stands again and is held again. Through the run-up, at cruise and riding free the body must be
//! drawn with the ship, without a visible jerk (CBMC_DrawWatch). With Disable Holds selected the deck
//! holds nothing by joints and the same sequence runs on the simulation alone: the cases about the
//! joints are skipped, and the roll toward the extreme ends where the body starts to slide. A body on
//! its wheels is not pushed across them by a roll: while a vehicle is slow the native wheel
//! simulation turns every suspension force upright, so gravity along the heeled deck meets nothing
//! across the wheels to pass to the joint, and the vehicle must stay held through the extreme roll.
class CBMC_DeckLockCheck : CBMC_Check
{
	static const float SETTLE_SECONDS = 8;
	static const float CRUISE_TIMEOUT_SECONDS = 60;
	static const float CRUISE_SECONDS = 6;
	//! After a sudden stop or start: the slide on the deck.
	static const float BREAK_SECONDS = 4;
	//! Time the body has to stand and be held again after a break.
	static const float RELOCK_SECONDS = 8;
	static const float STOP_TIMEOUT_SECONDS = 60;
	static const float STOP_SPEED = 0.3;
	static const float MODERATE_ROLL_DEGREES = 10;
	static const float MODERATE_ROLL_SECONDS = 6;
	//! The roll ramps at this rate, and the controller may turn the ship this fast.
	static const float ROLL_RATE_DEGREES = 4;
	static const float ROLL_CONTROL_RATE_DEGREES = 8;
	//! The controller changes the roll rate no faster than this, in degrees a second each second,
	//! the scale of a real ship's roll: 0.07 g along the deck 20 m from the roll axis.
	static const float ROLL_ACCELERATION_DEGREES = 2;
	static const float LEVEL_DEGREES = 0.5;
	static const float ROLL_TIMEOUT_SECONDS = 40;
	//! At the sideways break, gravity's pull along the deck must be the hold, the friction times the
	//! weight, within this many g.
	static const float HOLD_TOLERANCE_G = 0.05;
	static const float LIFT_SPEED = 3;
	static const float LIFT_SECONDS = 8;
	//! The held body is hit along the deck to this speed.
	static const float HIT_SPEED = 2;
	static const float HIT_SECONDS = 4;
	//! The push along the body grows this many g a second, up to MAX_PUSH_G.
	static const float PUSH_RAMP_G_PER_SECOND = 0.1;
	static const float MAX_PUSH_G = 1.5;
	static const float PUSH_TIMEOUT_SECONDS = 20;
	//! With the lock off, the free body must ride the deck surface as the ship gets under way again:
	//! the ship must reach this speed and the body move less than this far.
	static const float FREE_UNDERWAY_SECONDS = 10;
	static const float FREE_UNDERWAY_SPEED = 2;
	static const float FREE_RIDE_METRES = 0.25;
	static const float DROP_HEIGHT = 0.3;
	static const float PLACE_METRES = 0.05;
	static const float SLIDE_BREAK_METRES = 0.5;
	//! With the joints off, a body this fast against the deck during the extreme roll has started to
	//! slide.
	static const float SLIDE_SPEED = 0.1;
	static const float GRAVITY = 9.81;

	protected static CBMC_DeckLockCheck s_Active;

	protected ResourceName m_ContainerPrefab;
	protected vector m_vPoint;
	protected float m_fCruiseSpeed;
	protected float m_fRollDegrees;
	//! The deck holds nothing by joints: the sequence runs on the simulation alone.
	protected bool m_bJointsOff;
	//! The sea keeps the ocean material's authored waves.
	protected bool m_bWaves;
	//! The body's heading on the deck, in degrees from the ship's.
	protected float m_fYaw;

	protected IEntity m_Container;
	protected CBM_FlightDeckComponent m_Deck;
	protected ref FileHandle m_Data;
	protected float m_fWeightN;
	protected ref CBMC_DrawWatch m_DrawWatch = new CBMC_DrawWatch();

	protected string m_sPhase = "settle";
	protected float m_fPhaseStart;
	protected float m_fPhaseEnd = SETTLE_SECONDS;
	protected vector m_vPhaseStartLocal;
	protected int m_iPhaseSamples;
	protected int m_iPhaseLockedSamples;
	protected float m_fPhaseMaxDrift;
	protected float m_fPhaseMaxRelative;
	//! The body coming free and being held again during the phase.
	protected bool m_bPhaseUnlocked;
	protected float m_fPhaseUnlockTime = -1;
	protected string m_sPhaseUnlockReason;
	protected bool m_bPhaseLocked;
	protected float m_fPhaseLockTime = -1;
	protected bool m_bWasLocked;
	protected bool m_bLeftDeck;
	protected float m_fMinimumShipSpeed = 1000;
	protected vector m_vLiftStartLocal;

	//! The ship's roll under the check, written every physics step: the target, the rate the
	//! controller may turn at, whether the target ramps toward the extreme, and the side that rises.
	protected bool m_bRollControl;
	protected bool m_bRampRoll;
	protected float m_fRollTarget;
	protected float m_fRollRate;
	protected float m_fRollSign = 1;
	//! The roll rate last written, in degrees a second.
	protected float m_fRollCommand;
	//! The roll, and gravity's pull along the deck in g, when the joint broke sideways.
	protected float m_fBreakRoll = -1;
	protected float m_fBreakGravity = -1;
	//! The holds of the body's joints in units of its weight, as last read while it was held.
	protected float m_fHoldG;
	protected float m_fRollingG;
	//! The vehicle's wheels, null for the container.
	protected VehicleWheeledSimulation m_Wheels;
	//! The push along the body in g, written every physics step while pushing, and its value when
	//! the body came free.
	protected bool m_bPushing;
	protected float m_fPushG;
	protected float m_fPushBreakG = -1;

	//------------------------------------------------------------------------------------------------
	static bool IsSelected()
	{
		return CBMC_Check.SelectedName() == "deck-lock";
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's EntityEvent.SIMULATE, before the native step: the roll and the push are written
	//! once a step.
	static void VehicleSimulate(IEntity owner, float timeSlice)
	{
		if (!s_Active || s_Active.m_bFinished || owner != s_Active.m_Boat || !owner.GetPhysics())
			return;

		s_Active.ControlRoll(timeSlice);
		s_Active.Push(timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	//! A push through the body's centre of mass along its forward axis on the deck, ramped from zero:
	//! an impulse of the push times the weight over the step, before the step.
	protected void Push(float timeSlice)
	{
		if (!m_bPushing || !m_Container || timeSlice <= 0)
			return;

		m_fPushG = Math.Min(m_fPushG + PUSH_RAMP_G_PER_SECOND * timeSlice, MAX_PUSH_G);
		Physics physics = m_Container.GetPhysics();
		vector body[4];
		physics.GetDirectWorldTransform(body);
		physics.ApplyImpulseAt(body[3], PushDirection() * (m_fPushG * m_fWeightN * timeSlice));
	}

	//------------------------------------------------------------------------------------------------
	//! The body's forward axis along the deck: along a vehicle's wheels.
	protected vector PushDirection()
	{
		vector ship[4];
		vector body[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		m_Container.GetPhysics().GetDirectWorldTransform(body);
		vector up = ship[1];
		vector forward = body[2] - up * vector.Dot(body[2], up);
		forward.Normalize();
		return forward;
	}

	//------------------------------------------------------------------------------------------------
	//! Sets the vehicle's brakes as the native handbrake action does: on with the handbrake, or off.
	protected void SetBrakes(bool on)
	{
		if (!m_Wheels)
			return;

		if (on)
			m_Wheels.SetBreak(1, true);
		else
			m_Wheels.SetBreak(0, false);
	}

	//------------------------------------------------------------------------------------------------
	//! The hold the deck must give the body, in units of its weight: for a body on its wheels the
	//! tyres' sideways grip on the ship, the engine's cap for a tyre that does not slip, else the
	//! cargo friction.
	protected float ExpectedHoldG()
	{
		if (!m_Wheels)
			return m_Deck.GetCargoFriction();

		float sum;
		int count;
		for (int wheel = 0; wheel < m_Wheels.WheelCount(); wheel++)
		{
			IEntity contact = m_Wheels.WheelGetContactEntity(wheel);
			GameMaterial material = m_Wheels.WheelGetContactMaterial(wheel);
			if (!m_Wheels.WheelHasContact(wheel) || !contact || contact.GetRootParent() != m_Boat || !material || !material.GetVehicleInfo())
				continue;

			sum += Math.Pow(m_Wheels.WheelTyreGetLateralFrictionState(wheel), 0.6) * material.GetVehicleInfo().GetFrictionTread();
			count++;
		}

		if (count == 0)
			return m_Deck.GetCargoFriction();

		return sum / count;
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's mass and centre of mass, and every child part with a body, merged into the ship's or
	//! of its own: the deck parts must move with the ship's body.
	protected void LogShipParts()
	{
		Physics ship = m_Boat.GetPhysics();
		string parts;
		IEntity child = m_Boat.GetChildren();
		while (child)
		{
			Physics physics = child.GetPhysics();
			if (physics)
			{
				string name = child.GetName();
				EntityPrefabData data = child.GetPrefabData();
				if (name == string.Empty && data)
					name = FilePath.StripPath(data.GetPrefabName());

				parts += string.Format(" [%1 dynamic=%2 kinematic=%3 state=%4 geoms=%5]", name, physics.IsDynamic(), physics.IsKinematic(), physics.GetSimulationState(), physics.GetNumGeoms());
			}

			child = child.GetSibling();
		}

		Log(string.Format("event=deck_lock_parts ship_mass=%1 ship_com=%2 ship_geoms=%3%4", ship.GetMass().ToString(-1, 1), ship.GetCenterOfMass(), ship.GetNumGeoms(), parts));
	}

	//------------------------------------------------------------------------------------------------
	override protected bool ReadCheckArguments()
	{
		CBM_DeckTestComponent settings = DeckSettings();
		if (!settings || settings.m_eCheck != CBM_DeckAcceptance.HOLD)
		{
			Fail("select_hold_on_deck_test_in_workbench");
			return false;
		}
		m_ContainerPrefab = settings.m_sHoldBody;
		m_vPoint = settings.m_vHoldPoint;
		m_fCruiseSpeed = settings.m_fHoldSpeed;
		m_fRollDegrees = settings.m_fHoldRoll;
		m_bJointsOff = settings.m_bDisableHolds;
		m_bWaves = settings.m_bHoldWaves;
		m_fYaw = settings.m_fHoldYaw;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override protected void CalmSea()
	{
		super.CalmSea();
		if (m_bWaves && !m_bFinished)
		{
			if (!m_Ocean.SetParam("OceanWindSpeed", m_fAuthoredWindSpeed))
				Fail("authored_waves_not_set");
			Log(string.Format("event=sea check=deck-lock waves=1 wind=%1", m_fAuthoredWindSpeed));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A case about the joints, skipped when the deck holds nothing by joints.
	protected void LockCase(string name, bool passed, string details)
	{
		if (m_bJointsOff)
		{
			Log(string.Format("event=case_skipped check=deck-lock case=%1 reason=joints_off", name));
			return;
		}

		Case(name, passed, details);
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

		CBM_FlightDeckComponent.SetLockDisabled(m_bJointsOff);
		Resource resource = Resource.Load(m_ContainerPrefab);
		if (!resource || !resource.IsValid())
		{
			Fail("container_prefab_invalid prefab=" + m_ContainerPrefab);
			return;
		}

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Boat.GetTransform(params.Transform);
		params.Transform[3] = m_Boat.CoordToParent(m_vPoint + Vector(0, 2, 0));
		m_Container = GetGame().SpawnEntityPrefab(resource, m_World, params);
		if (!m_Container || !m_Container.GetPhysics())
		{
			Fail("container_spawn");
			return;
		}

		m_Container.SetName("CBMC_DeckLockCargo");
		Physics physics = m_Container.GetPhysics();
		if (!physics.IsDynamic() || physics.GetMass() <= 0)
		{
			Fail("container_not_dynamic");
			return;
		}

		vector mins, maxs;
		m_Container.GetBounds(mins, maxs);
		vector ship[4];
		vector local[4];
		vector target[4];
		m_Boat.GetTransform(ship);
		Math3D.AnglesToMatrix(Vector(m_fYaw, 0, 0), local);
		Math3D.MatrixMultiply4(ship, local, target);
		target[3] = m_Boat.CoordToParent(m_vPoint + Vector(0, DROP_HEIGHT - mins[1], 0));
		physics.SetVelocity(m_Boat.GetPhysics().GetVelocityAt(target[3]));
		physics.SetAngularVelocity(vector.Zero);
		m_Container.SetTransform(target);
		m_fWeightN = physics.GetMass() * GRAVITY;
		if (m_vPoint[0] < 0)
			m_fRollSign = -1;

		// A vehicle stands parked, as the game parks one: its handbrake on.
		m_Wheels = VehicleWheeledSimulation.Cast(m_Container.FindComponent(VehicleWheeledSimulation));
		SetBrakes(true);

		m_Data = FileIO.OpenFile("$profile:deck-lock.csv", FileMode.WRITE);
		if (!m_Data)
		{
			Fail("measurement_file");
			return;
		}

		m_Data.WriteLine("t,phase,ship_speed,roll_deg,locked,gravity_g,hold_g,rolling_g,push_g,local_x,local_y,local_z,relative_speed,drawn_x,drawn_y,drawn_z,ship_response,body_response,body_layer,body_state,trim_x,trim_z,tracked,carried,ship_vx,ship_vy,ship_vz,body_tilt_deg");
		m_vPhaseStartLocal = BodyLocal();
		LogShipParts();
		s_Active = this;
		Log(string.Format("event=deck_lock_setup point=%1 cruise_speed=%2 roll_degrees=%3 mass=%4 friction=%5 local=%6 roll_sign=%7 joints=%8", m_vPoint, m_fCruiseSpeed, m_fRollDegrees, physics.GetMass().ToString(-1, 0), m_Deck.GetCargoFriction().ToString(-1, 2), m_vPhaseStartLocal, m_fRollSign, !m_bJointsOff) + string.Format(" yaw=%1", m_fYaw));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (!m_Container || !m_Container.GetPhysics())
		{
			Fail("container_missing");
			return;
		}

		vector local = BodyLocal();
		bool aboard = DeckSettings().IsAboard(local);
		if (!aboard && !m_bLeftDeck)
		{
			m_bLeftDeck = true;
			Case("stays_aboard", false, string.Format("phase=%1 t=%2 local=%3", m_sPhase, t.ToString(-1, 2), local));
			Finish();
			return;
		}

		m_DrawWatch.Sample(m_Boat, m_Container);
		bool locked = m_Deck.IsLocked(m_Container);
		if (locked != m_bWasLocked)
		{
			if (locked)
			{
				m_bPhaseLocked = true;
				m_fPhaseLockTime = t;
			}
			else
			{
				if (!m_bPhaseUnlocked)
				{
					m_fPhaseUnlockTime = t;
					m_sPhaseUnlockReason = m_Deck.GetLastRelease(m_Container);
				}

				m_bPhaseUnlocked = true;
			}

			Log(string.Format("event=deck_lock_event phase=%1 t=%2 locked=%3 release=%4 roll_deg=%5 gravity_g=%6 ship_speed=%7 local=%8", m_sPhase, t.ToString(-1, 2), locked, m_Deck.GetLastRelease(m_Container), RollDegrees().ToString(-1, 2), GravityAlongDeck().ToString(-1, 3), ShipSpeed().ToString(-1, 2), local));
			m_bWasLocked = locked;
		}

		RunPhase(t, local, locked);
		if (m_bFinished)
			return;

		Sample(t, local, locked);
		if (t >= m_fPhaseEnd)
			ClosePhase(t, local, locked);
	}

	//------------------------------------------------------------------------------------------------
	//! What a phase does every frame and when it ends early.
	protected void RunPhase(float t, vector local, bool locked)
	{
		float roll = Math.AbsFloat(RollDegrees());
		switch (m_sPhase)
		{
			case "run_up":
			{
				if (ShipSpeed() >= m_fCruiseSpeed)
				{
					m_fPhaseEnd = t;
				}
				else if (t - m_fPhaseStart > CRUISE_TIMEOUT_SECONDS)
				{
					Case("reaches_cruise", false, string.Format("ship_speed=%1 seconds=%2", ShipSpeed().ToString(-1, 2), CRUISE_TIMEOUT_SECONDS));
					Finish();
				}

				break;
			}
			case "cruise":
			{
				m_Helm.SetThrottle(Math.Clamp((m_fCruiseSpeed - ShipSpeed()) * 0.35, -1, 1));
				m_fMinimumShipSpeed = Math.Min(m_fMinimumShipSpeed, ShipSpeed());
				break;
			}
			case "stop_astern":
			{
				if (SpeedAhead() < STOP_SPEED)
				{
					m_Helm.SetThrottle(0);
					m_fPhaseEnd = t;
				}

				break;
			}
			case "extreme_roll":
			{
				if (m_bPhaseUnlocked || (m_bJointsOff && RelativeSpeed() > SLIDE_SPEED))
				{
					m_fBreakRoll = roll;
					m_fBreakGravity = GravityAlongDeck();
					m_fPhaseEnd = t;
				}
				else if (roll >= m_fRollDegrees - 1)
				{
					m_fPhaseEnd = t;
				}

				break;
			}
			case "roll_back":
			{
				if (roll < LEVEL_DEGREES)
					m_fPhaseEnd = t;

				break;
			}
			case "push":
			{
				// Once free, or never held, the body is let be: a vehicle brakes to a stand again.
				if (m_bPushing && (m_bPhaseUnlocked || !locked))
				{
					m_bPushing = false;
					m_fPushBreakG = m_fPushG;
					m_fPushG = 0;
					SetBrakes(true);
					Log(string.Format("event=deck_lock_push t=%1 push_g=%2 release=%3 rolling_g=%4 hold_g=%5", t.ToString(-1, 2), m_fPushBreakG.ToString(-1, 3), m_sPhaseUnlockReason, m_fRollingG.ToString(-1, 3), m_fHoldG.ToString(-1, 3)));
					m_fPhaseEnd = t;
				}

				break;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Turns the ship about its own forward axis toward the roll target, the target ramping toward
	//! the extreme when asked. Written once a physics step, before it: written once a frame, the
	//! rate would sag against the hull's righting between writes and jolt back at each, a push on
	//! the deck the check does not mean. The rate eases in and out at ROLL_ACCELERATION_DEGREES, as a
	//! ship's roll does: a rate stepped at once jolts the deck sideways far beyond any friction.
	protected void ControlRoll(float timeSlice)
	{
		if (!m_bRollControl)
			return;

		if (m_bRampRoll)
			m_fRollTarget = m_fRollSign * Math.Min(Math.AbsFloat(m_fRollTarget) + ROLL_RATE_DEGREES * timeSlice, m_fRollDegrees);

		// No faster than the rate from which the roll can still ease to a stop at the target.
		float error = m_fRollTarget - RollDegrees();
		float limit = Math.Min(m_fRollRate, Math.Sqrt(2 * ROLL_ACCELERATION_DEGREES * Math.AbsFloat(error)));
		float rate = Math.Clamp(error * 2, -limit, limit);
		float change = ROLL_ACCELERATION_DEGREES * timeSlice;
		m_fRollCommand = Math.Clamp(rate, m_fRollCommand - change, m_fRollCommand + change);
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		m_Boat.GetPhysics().SetAngularVelocity(ship[2] * (m_fRollCommand * Math.DEG2RAD));
	}

	//------------------------------------------------------------------------------------------------
	//! The body's centre of mass in the ship's model frame, from both physics poses of the last step.
	//! Entity transforms are where the engine draws a body between steps, moved along its velocity.
	protected vector BodyLocal()
	{
		vector ship[4];
		vector body[4];
		Physics shipPhysics = m_Boat.GetPhysics();
		shipPhysics.GetDirectWorldTransform(ship);
		m_Container.GetPhysics().GetDirectWorldTransform(body);
		vector offset = body[3] - ship[3];
		return Vector(vector.Dot(offset, ship[0]), vector.Dot(offset, ship[1]), vector.Dot(offset, ship[2])) + shipPhysics.GetCenterOfMass();
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's roll in degrees, positive with the starboard side up.
	protected float RollDegrees()
	{
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		vector right = ship[0];
		return Math.Asin(Math.Clamp(right[1], -1, 1)) * Math.RAD2DEG;
	}

	//------------------------------------------------------------------------------------------------
	//! Gravity's pull along the tilted deck, in units of the weight.
	protected float GravityAlongDeck()
	{
		vector ship[4];
		m_Boat.GetPhysics().GetDirectWorldTransform(ship);
		vector up = ship[1];
		float upright = up[1];
		return Math.Sqrt(Math.Max(0, 1 - upright * upright));
	}

	//------------------------------------------------------------------------------------------------
	protected float ShipSpeed()
	{
		return m_Boat.GetPhysics().GetVelocity().Length();
	}

	//------------------------------------------------------------------------------------------------
	protected float SpeedAhead()
	{
		return vector.Dot(m_Boat.GetPhysics().GetVelocity(), m_Boat.GetTransformAxis(2));
	}

	//------------------------------------------------------------------------------------------------
	//! The body's speed against the deck along it. A carried vehicle's velocity reads against the
	//! deck between steps; its shift gives the true one back.
	protected float RelativeSpeed()
	{
		Physics physics = m_Container.GetPhysics();
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector relative = physics.GetVelocity() + m_Deck.GetAppliedShift(m_Container) - m_Boat.GetPhysics().GetVelocityAt(transform[3]);
		vector up = m_Boat.GetTransformAxis(1);
		relative = relative - up * vector.Dot(relative, up);
		return relative.Length();
	}

	//------------------------------------------------------------------------------------------------
	protected void ClosePhase(float t, vector local, bool locked)
	{
		float drift = vector.Distance(local, m_vPhaseStartLocal);
		float hold = m_Deck.GetHoldForce(m_Container);
		Log(string.Format("event=deck_lock_phase phase=%1 t=%2 seconds=%3 samples=%4 locked_samples=%5 ship_speed=%6 roll_deg=%7 drift=%8 max_drift=%9", m_sPhase, t.ToString(-1, 2), (t - m_fPhaseStart).ToString(-1, 2), m_iPhaseSamples, m_iPhaseLockedSamples, ShipSpeed().ToString(-1, 2), RollDegrees().ToString(-1, 2), drift.ToString(-1, 4), m_fPhaseMaxDrift.ToString(-1, 4)));
		string details = string.Format("seconds=%1 ship_speed=%2 roll_deg=%3 drift_m=%4 max_drift_m=%5 max_relative_speed=%6 locked_samples=%7 samples=%8 locked_now=%9", (t - m_fPhaseStart).ToString(-1, 2), ShipSpeed().ToString(-1, 2), RollDegrees().ToString(-1, 2), drift.ToString(-1, 4), m_fPhaseMaxDrift.ToString(-1, 4), m_fPhaseMaxRelative.ToString(-1, 3), m_iPhaseLockedSamples, m_iPhaseSamples, locked);
		details += string.Format(" unlocked=%1 release=%2 relocked=%3 hold_g=%4 local=%5", m_bPhaseUnlocked, m_sPhaseUnlockReason, m_bPhaseLocked, (hold / m_fWeightN).ToString(-1, 3), local);
		bool heldThroughout = m_iPhaseSamples > 0 && m_iPhaseLockedSamples == m_iPhaseSamples && !m_bPhaseUnlocked;
		// A break the engine made in the phase's first half second.
		bool brokeAtOnce = m_bPhaseUnlocked && m_fPhaseUnlockTime - m_fPhaseStart < 0.5 && m_sPhaseUnlockReason == "broken";
		string next;
		float seconds;
		switch (m_sPhase)
		{
			case "settle":
			{
				Case("settled_on_deck", (locked || m_bJointsOff) && RelativeSpeed() < 0.1, details);
				LockCase("locks_at_rest", locked, details);
				LockCase("held_by_joint_not_hierarchy", locked && !m_Container.GetParent(), details);
				float expected = ExpectedHoldG();
				float rolling = m_Deck.GetRollingHoldForce(m_Container);
				string holds = details + string.Format(" expected_hold_g=%1 weight_N=%2 hold_N=%3 rolling_N=%4", expected.ToString(-1, 3), m_fWeightN.ToString(-1, 0), hold.ToString(-1, 0), rolling.ToString(-1, 0));
				if (m_Wheels)
				{
					float expectedRolling = m_Deck.GetRollingHold() * m_fWeightN;
					LockCase("hold_is_tyre_grip_times_weight", locked && Math.AbsFloat(hold - expected * m_fWeightN) < 0.02 * expected * m_fWeightN, holds);
					LockCase("rolling_hold_is_its_share_of_weight", locked && Math.AbsFloat(rolling - expectedRolling) < 0.02 * expectedRolling, holds + string.Format(" rolling_hold_g=%1", m_Deck.GetRollingHold().ToString(-1, 2)));
				}
				else
				{
					LockCase("hold_is_friction_times_weight", locked && Math.AbsFloat(hold - expected * m_fWeightN) < 0.02 * expected * m_fWeightN, holds);
				}

				next = "run_up";
				seconds = CRUISE_TIMEOUT_SECONDS + 1;
				break;
			}
			case "run_up":
			{
				Case("reaches_cruise", ShipSpeed() >= m_fCruiseSpeed, details);
				LockCase("locked_through_run_up", heldThroughout, details);
				Case("holds_place_through_run_up", m_fPhaseMaxDrift < PLACE_METRES, details);
				Case("drawn_with_ship_through_run_up", m_DrawWatch.IsSmooth(), details + m_DrawWatch.Describe());
				next = "cruise";
				seconds = CRUISE_SECONDS;
				break;
			}
			case "cruise":
			{
				LockCase("locked_at_cruise", heldThroughout && m_fMinimumShipSpeed >= 0.8 * m_fCruiseSpeed, details + string.Format(" minimum_ship_speed=%1", m_fMinimumShipSpeed.ToString(-1, 2)));
				Case("holds_place_at_cruise", m_fPhaseMaxDrift < PLACE_METRES, details);
				Case("drawn_with_ship_at_cruise", m_DrawWatch.IsSmooth(), details + m_DrawWatch.Describe());
				next = "sudden_stop";
				seconds = BREAK_SECONDS;
				break;
			}
			case "sudden_stop":
			{
				LockCase("sudden_stop_breaks", brokeAtOnce, details);
				Case("stop_slides_forward", local[2] - m_vPhaseStartLocal[2] > SLIDE_BREAK_METRES, details);
				next = "relock_stop";
				seconds = RELOCK_SECONDS;
				break;
			}
			case "relock_stop":
			{
				LockCase("relocks_after_stop", locked, details);
				next = "sudden_start";
				seconds = BREAK_SECONDS;
				break;
			}
			case "sudden_start":
			{
				LockCase("sudden_start_breaks", brokeAtOnce, details);
				Case("start_slides_aft", m_vPhaseStartLocal[2] - local[2] > SLIDE_BREAK_METRES, details);
				next = "relock_start";
				seconds = RELOCK_SECONDS;
				break;
			}
			case "relock_start":
			{
				LockCase("relocks_after_start", locked, details);
				next = "stop_astern";
				seconds = STOP_TIMEOUT_SECONDS;
				break;
			}
			case "stop_astern":
			{
				Case("ship_stops", SpeedAhead() < STOP_SPEED, details);
				Case("holds_through_stop", (heldThroughout || m_bJointsOff) && m_fPhaseMaxDrift < PLACE_METRES, details);
				next = "moderate_roll";
				seconds = MODERATE_ROLL_SECONDS;
				break;
			}
			case "moderate_roll":
			{
				Case("holds_at_moderate_roll", (heldThroughout || m_bJointsOff) && m_fPhaseMaxDrift < PLACE_METRES && Math.AbsFloat(RollDegrees()) > MODERATE_ROLL_DEGREES - 2, details);
				next = "extreme_roll";
				seconds = ROLL_TIMEOUT_SECONDS;
				break;
			}
			case "extreme_roll":
			{
				string pull = string.Format(" break_roll_deg=%1 gravity_g=%2 hold_g=%3", m_fBreakRoll.ToString(-1, 2), m_fBreakGravity.ToString(-1, 3), m_fHoldG.ToString(-1, 3));
				if (m_bJointsOff)
					Log(string.Format("event=deck_lock_slide slid=%1 roll_deg=%2 gravity_g=%3 friction=%4", m_fBreakRoll >= 0, m_fBreakRoll.ToString(-1, 2), m_fBreakGravity.ToString(-1, 3), m_Deck.GetCargoFriction().ToString(-1, 2)));

				if (m_Wheels)
				{
					LockCase("held_through_extreme_roll", heldThroughout && m_fPhaseMaxDrift < PLACE_METRES && Math.AbsFloat(RollDegrees()) >= m_fRollDegrees - 1, details + pull);
				}
				else
				{
					LockCase("breaks_on_extreme_roll", m_bPhaseUnlocked && m_sPhaseUnlockReason == "broken", details + pull);
					LockCase("breaks_when_gravity_reaches_hold", m_bPhaseUnlocked && Math.AbsFloat(m_fBreakGravity - m_fHoldG) < HOLD_TOLERANCE_G, details + pull);
				}
				next = "roll_back";
				seconds = ROLL_TIMEOUT_SECONDS;
				break;
			}
			case "roll_back":
			{
				next = "relock_roll";
				seconds = RELOCK_SECONDS;
				break;
			}
			case "relock_roll":
			{
				LockCase("relocks_after_roll", locked, details);
				m_bRollControl = false;
				next = "lift";
				seconds = LIFT_SECONDS;
				break;
			}
			case "lift":
			{
				vector horizontal = local - m_vLiftStartLocal;
				horizontal[1] = 0;
				LockCase("lift_breaks", m_bPhaseUnlocked && m_fPhaseUnlockTime - m_fPhaseStart < 1 && m_sPhaseUnlockReason == "rise", details);
				Case("lift_returns_to_deck", Math.AbsFloat(local[1] - m_vLiftStartLocal[1]) < 0.15, details);
				Case("lift_keeps_place", horizontal.Length() < 0.3, details + string.Format(" horizontal_m=%1", horizontal.Length().ToString(-1, 3)));
				LockCase("relocks_after_lift", locked && m_bPhaseLocked, details);
				next = "hit";
				seconds = HIT_SECONDS;
				break;
			}
			case "hit":
			{
				LockCase("hit_breaks", brokeAtOnce, details);
				LockCase("relocks_after_hit", locked && m_bPhaseLocked, details);
				next = "push";
				seconds = PUSH_TIMEOUT_SECONDS;
				break;
			}
			case "push":
			{
				// The hold along the body: the rolling hold of a vehicle, its brakes off, else the
				// friction hold.
				m_bPushing = false;
				m_fPushG = 0;
				SetBrakes(true);
				float along = m_fHoldG;
				if (m_Wheels)
					along = m_fRollingG;

				string push = string.Format(" push_g=%1 along_hold_g=%2", m_fPushBreakG.ToString(-1, 3), along.ToString(-1, 3));
				LockCase("push_breaks", m_bPhaseUnlocked && m_sPhaseUnlockReason == "broken", details + push);
				LockCase("breaks_when_push_reaches_hold", m_bPhaseUnlocked && Math.AbsFloat(m_fPushBreakG - along) < HOLD_TOLERANCE_G, details + push);
				next = "relock_push";
				seconds = RELOCK_SECONDS;
				break;
			}
			case "relock_push":
			{
				LockCase("relocks_after_push", locked, details);
				next = "free_underway";
				seconds = FREE_UNDERWAY_SECONDS;
				break;
			}
			case "free_underway":
			{
				Case("free_cargo_rides_underway", ShipSpeed() >= FREE_UNDERWAY_SPEED && m_fPhaseMaxDrift < FREE_RIDE_METRES, details);
				Case("drawn_with_ship_riding_free", m_DrawWatch.IsSmooth(), details + m_DrawWatch.Describe());
				Case("stays_aboard", !m_bLeftDeck, details);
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
		m_vPhaseStartLocal = local;
		m_iPhaseSamples = 0;
		m_iPhaseLockedSamples = 0;
		m_fPhaseMaxDrift = 0;
		m_fPhaseMaxRelative = 0;
		m_bPhaseUnlocked = false;
		m_fPhaseUnlockTime = -1;
		m_sPhaseUnlockReason = string.Empty;
		m_bPhaseLocked = false;
		m_fPhaseLockTime = -1;
		m_DrawWatch.Reset();
		Physics ship = m_Boat.GetPhysics();
		switch (phase)
		{
			case "run_up":
			{
				m_Helm.SetHandling(3);
				if (!m_Helm.StartEngine())
				{
					Fail("ship_engine_start");
					return;
				}

				m_Helm.SetThrottle(1);
				break;
			}
			case "sudden_stop":
			{
				m_Helm.SetThrottle(0);
				ship.SetVelocity(vector.Zero);
				ship.SetAngularVelocity(vector.Zero);
				break;
			}
			case "sudden_start":
			{
				ship.SetVelocity(m_Boat.GetTransformAxis(2) * m_fCruiseSpeed);
				ship.SetAngularVelocity(vector.Zero);
				break;
			}
			case "stop_astern":
			{
				m_Helm.SetThrottle(-1);
				break;
			}
			case "moderate_roll":
			{
				m_bRollControl = true;
				m_bRampRoll = false;
				m_fRollRate = ROLL_CONTROL_RATE_DEGREES;
				m_fRollTarget = m_fRollSign * MODERATE_ROLL_DEGREES;
				break;
			}
			case "extreme_roll":
			{
				m_bRampRoll = true;
				break;
			}
			case "roll_back":
			{
				m_bRampRoll = false;
				m_fRollTarget = 0;
				break;
			}
			case "lift":
			{
				m_vLiftStartLocal = local;
				Physics physics = m_Container.GetPhysics();
				vector transform[4];
				physics.GetDirectWorldTransform(transform);
				// A carried vehicle's velocity reads against the deck between steps.
				physics.SetVelocity(ship.GetVelocityAt(transform[3]) - m_Deck.GetAppliedShift(m_Container) + m_Boat.GetTransformAxis(1) * LIFT_SPEED);
				break;
			}
			case "hit":
			{
				// A blow along the deck at the body's centre of mass, as from a vehicle or a blast.
				Physics physics = m_Container.GetPhysics();
				vector centre[4];
				physics.GetDirectWorldTransform(centre);
				physics.ApplyImpulseAt(centre[3], m_Boat.GetTransformAxis(2) * (physics.GetMass() * HIT_SPEED));
				break;
			}
			case "push":
			{
				// A vehicle's brakes come off: along its wheels only the rolling hold holds it.
				SetBrakes(false);
				m_fPushG = 0;
				m_fPushBreakG = -1;
				m_bPushing = true;
				break;
			}
			case "free_underway":
			{
				// The lock off, the free body rests on the deck through the engine's own contacts alone
				// while the ship gets under way.
				CBM_FlightDeckComponent.SetLockDisabled(true);
				m_Helm.SetThrottle(1);
				break;
			}
		}

		Log(string.Format("event=stage check=deck-lock stage=%1 t=%2 ship_speed=%3 roll_deg=%4 locked=%5 local=%6", phase, t.ToString(-1, 2), ShipSpeed().ToString(-1, 2), RollDegrees().ToString(-1, 2), m_Deck.IsLocked(m_Container), local));
	}

	//------------------------------------------------------------------------------------------------
	//! Once a frame.
	protected void Sample(float t, vector local, bool locked)
	{
		float relative = RelativeSpeed();
		m_iPhaseSamples++;
		if (locked)
			m_iPhaseLockedSamples++;

		m_fPhaseMaxDrift = Math.Max(m_fPhaseMaxDrift, vector.Distance(local, m_vPhaseStartLocal));
		m_fPhaseMaxRelative = Math.Max(m_fPhaseMaxRelative, relative);
		float holdG = m_Deck.GetHoldForce(m_Container) / m_fWeightN;
		float rollingG = m_Deck.GetRollingHoldForce(m_Container) / m_fWeightN;
		if (locked)
		{
			m_fHoldG = holdG;
			m_fRollingG = rollingG;
		}

		if (!m_Data)
			return;

		string row = string.Format("%1,%2,%3,%4,%5,%6,%7,%8,%9,", t.ToString(-1, 3), m_sPhase, ShipSpeed().ToString(-1, 3), RollDegrees().ToString(-1, 2), locked, GravityAlongDeck().ToString(-1, 4), holdG.ToString(-1, 4), rollingG.ToString(-1, 4), m_fPushG.ToString(-1, 4));
		vector drawn = m_DrawWatch.GetDrawnLocal();
		row += local[0].ToString(-1, 3) + "," + local[1].ToString(-1, 3) + "," + local[2].ToString(-1, 3) + "," + relative.ToString(-1, 4) + ",";
		row += drawn[0].ToString(-1, 4) + "," + drawn[1].ToString(-1, 4) + "," + drawn[2].ToString(-1, 4);
		Physics bodyPhysics = m_Container.GetPhysics();
		row += string.Format(",%1,%2,%3,%4", m_Boat.GetPhysics().GetResponseIndex(), bodyPhysics.GetResponseIndex(), bodyPhysics.GetInteractionLayer(), bodyPhysics.GetSimulationState());
		vector trim = m_Deck.GetLastRoundingTrim();
		row += string.Format(",%1,%2,%3,%4", trim[0].ToString(-1, 5), trim[2].ToString(-1, 5), m_Deck.IsHoldingCargo(m_Container), m_Deck.IsCarrying(m_Container));
		vector shipVelocity = m_Boat.VectorToLocal(m_Boat.GetPhysics().GetVelocity());
		float tilt = Math.Acos(Math.Clamp(vector.Dot(m_Container.GetTransformAxis(1), m_Boat.GetTransformAxis(1)), -1, 1)) * Math.RAD2DEG;
		row += string.Format(",%1,%2,%3,%4", shipVelocity[0].ToString(-1, 3), shipVelocity[1].ToString(-1, 3), shipVelocity[2].ToString(-1, 3), tilt.ToString(-1, 2));
		m_Data.WriteLine(row);
	}

	//------------------------------------------------------------------------------------------------
	override protected void End()
	{
		s_Active = null;
		CBM_FlightDeckComponent.SetLockDisabled(false);
		if (m_Data)
		{
			m_Data.Close();
			m_Data = null;
		}

		if (m_Container)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Container);

		super.End();
	}
}
