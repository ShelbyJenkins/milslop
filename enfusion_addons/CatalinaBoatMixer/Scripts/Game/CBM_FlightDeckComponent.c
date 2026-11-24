[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Carries vehicles in the deck velocity frame and holds settled vehicles and cargo with breakable friction joints.")]
class CBM_FlightDeckComponentClass : ScriptComponentClass
{
}

class CBM_DeckPose
{
	int Reference;
	ref array<int> Updates = {};
	ref array<RplId> Ids = {};
	ref array<float> Places = {};
	//! Positive while supported; negative during flight. Magnitude blends back to native playback.
	ref array<float> Weights = {};
}

//! Preserve the native observer pose while exact playback draws over it.
class CBM_DeckPlaybackBlend
{
	vector Native[4];
	vector Written[4];
	bool Placed;
	float Entered;
	//! A landed pilot's pose and motion in the ship's frame when the track took the vehicle on.
	vector Entry[4];
	vector EntryVelocity;
	vector EntryTurn;

	static float Ease(float value)
	{
		value = Math.Clamp(value, 0, 1);
		return value * value * (3 - 2 * value);
	}

	void Apply(IEntity body, vector target[4], float weight)
	{
		if (weight <= 0)
			return;
		vector current[4];
		body.GetWorldTransform(current);
		bool changed = !Placed;
		for (int row = 0; row < 4; row++)
			changed = changed || current[row] != Written[row];
		if (changed)
			Math3D.MatrixCopy(current, Native);
		float now = body.GetWorld().GetWorldTime() / 1000;
		if (!Placed)
			Entered = now;
		weight *= Ease(now - Entered);
		if (weight < 1)
		{
			array<float> poses = {};
			CBM_ShipPlaybackComponent.PackPose(Native, poses);
			CBM_ShipPlaybackComponent.PackPose(target, poses);
			CBM_ShipPlaybackComponent.BlendPose(poses, 0, poses, 1, weight, target);
		}
		body.SetWorldTransform(target);
		body.Update();
		Math3D.MatrixCopy(target, Written);
		Placed = true;
	}

	//! The pilot's own vehicle after a landing. Continue its incoming motion in ship space through
	//! the one-second entry blend: re-reading overwritten world poses loses motion between frames.
	void ApplyLanding(IEntity body, vector target[4], CBM_DeckPilotedVehicle piloted, bool frameEnd)
	{
		// The entry pose is the one the frame ends on.
		if (!Placed && !frameEnd)
			return;
		vector current[4], ship[4];
		body.GetWorldTransform(current);
		piloted.LandingDeck.GetOwner().GetWorldTransform(ship);
		Math3D.MatrixCopy(current, Native);
		float now = body.GetWorld().GetWorldTime() / 1000;
		if (!Placed)
		{
			Entered = now;
			Math3D.MatrixInvMultiply4(ship, current, Entry);
			EntryVelocity = piloted.RelativeVelocity;
			EntryTurn = piloted.RelativeTurn;
			if (!piloted.Measured)
			{
				Physics physics = body.GetPhysics();
				EntryVelocity = (physics.GetVelocityAt(current[3]) - piloted.LandingDeck.DeckVelocityAt(current[3])).InvMultiply3(ship);
				EntryTurn = (physics.GetAngularVelocity() - piloted.LandingDeck.DeckTurn()).InvMultiply3(ship);
			}
		}
		float elapsed = now - Entered;
		float entrance = Ease(elapsed);
		if (entrance < 1)
		{
			vector local[4], start[4];
			Math3D.MatrixCopy(Entry, local);
			local[3] = local[3] + EntryVelocity * elapsed;
			float speed = EntryTurn.Length();
			if (speed > 0.0001)
			{
				vector axis = EntryTurn / speed;
				float angle = speed * elapsed;
				for (int row = 0; row < 3; row++)
				{
					vector basis = Entry[row];
					vector cross = Vector(axis[1] * basis[2] - axis[2] * basis[1], axis[2] * basis[0] - axis[0] * basis[2], axis[0] * basis[1] - axis[1] * basis[0]);
					local[row] = basis * Math.Cos(angle) + cross * Math.Sin(angle) + axis * vector.Dot(axis, basis) * (1 - Math.Cos(angle));
				}
			}
			Math3D.MatrixMultiply4(ship, local, start);
			array<float> poses = {};
			CBM_ShipPlaybackComponent.PackPose(start, poses);
			CBM_ShipPlaybackComponent.PackPose(target, poses);
			CBM_ShipPlaybackComponent.BlendPose(poses, 0, poses, 1, entrance, target);
		}
		body.SetWorldTransform(target);
		body.Update();
		Math3D.MatrixCopy(target, Written);
		Placed = true;
	}
}

//! Per-vehicle motion temporarily removed around native simulation.
class CBM_DeckCarriedVehicle
{
	IEntity Entity;
	VehicleBaseSimulation Simulation;
	vector Shift;
	//! World angular velocity removed with Shift, in radians/s.
	vector TurnShift;
	vector DeckVelocity;
	//! Pending: subtract next step. Applied: subtraction awaits restoration.
	bool Pending;
	bool Applied;
	int CarriedSteps;
	bool WasSimulated;
	//! Completed grounded physics since the last hull placement, in ms.
	float PlaybackPhysics;
	//! Native damping has no getter; loaded from the vehicle prefab.
	float Damping;
	float AngularDamping;
	//! Briefly carry a deliberately placed vehicle while its first ground query completes.
	float PlacementGrace;
	ref CBM_DeckHeldCargo Hold;
	//! Null unless a car or helicopter.
	CBM_DeckPilotedVehicle Piloted;
}

//! Friction hold and contact state for a tracked body.
class CBM_DeckHeldCargo
{
	IEntity Entity;
	//! Null for cargo without wheels or skids.
	VehicleBaseSimulation Simulation;
	int Steps;
	Physics6DOFJoint Joint;
	//! Separate hold along rolling wheels.
	Physics6DOFSpringJoint RollingJoint;
	//! Unbreakable support replaces held cargo contacts with the ship.
	Physics6DOFJoint SupportJoint;
	Physics6DOFJoint TiltJoint;
	ref array<Physics6DOFSpringJoint> SpringRows = {};
	bool Locked;
	bool WasSupported;
	float Departure;
	//! Locked centre of mass and axes in ship model space.
	vector LockedLocal;
	ref array<vector> LockedAxes = {};
	//! Last physics-step position; detects teleports before a support joint pulls back.
	vector StepLocal;
	bool SleepingPoseChecked;
	vector SleepingShipPose[4];
	vector SleepingBodyPose[4];
	float HoldN;
	float RollingHoldN;
	vector StillDisplacement;
	float StillSeconds;
	vector StillUp;
	bool TiltLocked;
	float ReleaseCooldown;
	string LastRelease;
	string LastReleaseDetails;
	bool NoHoldWarned;
	//! World seconds at which the driver last used a control; -1 before any.
	float DrivenAt = -1;
	//! Saved destructible response index; -1 while unmodified.
	int OwnResponse = -1;
}

//! A car or helicopter a deck has carried. Its pilot's client simulates it too and draws the ship a
//! playback delay late, so that copy and the server's cannot agree both against the ship and in
//! the world. While a deck supports the vehicle the server leaves the pilot's copy uncorrected.
//! Off the deck the pilot reports its pose in the frame of the ship it draws; the server's copy
//! takes that up, leaving the pilot's untouched.
class CBM_DeckPilotedVehicle
{
	//! Server allowance for position, angle, linear and angular velocity while uncorrected.
	static const float ALLOWANCE = 100000;
	//! The deck track must report the pilot's vehicle unsupported this long before it flies free.
	static const float HANDOVER_SECONDS = 0.15;
	static const float SEND_SECONDS = 0.03;
	//! Corrections stay off after support ends until the pilot's first report can arrive.
	static const float RELEASE_SECONDS = 1;
	static const float STALE_SECONDS = 0.5;
	//! The followed frame is the ship's this close to its bounds, and the world's CLEAR_METRES further.
	static const float NEAR_METRES = 5;
	static const float CLEAR_METRES = 15;
	static const float CLEAR_SECONDS = 0.5;
	//! A report further than this from the server's copy is not a nearby pilot's.
	static const float FOLLOW_METRES = 10;

	IEntity Entity;
	VehicleBaseSimulation Simulation;
	NwkCarMovementComponent Car;
	NwkHeliMovementComponent Helicopter;
	//! The deck the pilot's client flies beside, or whose frame the server follows.
	CBM_FlightDeckComponent Deck;

	//! Server: native corrections are off, and when a deck last supported the vehicle.
	bool Uncorrected;
	float SupportedAt = -1000;
	//! Server: the pilot's newest report. Pose, velocity and turn in the ship frame it shows, then
	//! the share of the world frame in the followed frame.
	ref array<float> Flight;
	WorldTimestamp FlightMoment;
	float FollowedAt = -1000;
	//! The pilot's ship-relative contact pose, reported once per arrival.
	ref array<float> LandingPose;
	WorldTimestamp LandingTime;
	CBM_FlightDeckComponent LandingDeck;

	//! Pilot's client: this client simulates the vehicle.
	bool Mine;
	//! Pilot's client: simulated free of the deck track while the server's copy follows its reports.
	bool Flying;
	float UnsupportedSince = -1;
	float ClearSince;
	float SentAt;
	bool LandingArmed;
	float AirSeconds;
	//! Linear and angular velocity against the ship as drawn, in its frame.
	vector RelativeVelocity;
	vector RelativeTurn;
	//! World motion of the drawn deck beneath the vehicle's centre of mass.
	vector DeckVelocity;
	vector DeckTurn;
	bool Measured;
	float MeasuredAt = -1;
	vector ShipBefore[4];
	WorldTimestamp ShipMomentBefore;
	bool ShipBeforeKnown;

	void SetUncorrected(bool uncorrected)
	{
		if (uncorrected)
		{
			if (Car)
				Car.SetAllowance(false, ALLOWANCE, ALLOWANCE, ALLOWANCE, ALLOWANCE);
			else
				Helicopter.SetAllowance(false, ALLOWANCE, ALLOWANCE, ALLOWANCE, ALLOWANCE);
		}
		else if (Uncorrected)
		{
			// No allowance getter exists. Car and helicopter native defaults match in build
			// 26266485; custom allowances set by another script are not restored.
			if (Car)
				Car.SetAllowance(true, 300, 0.003, 0.3, 0.25);
			else
				Helicopter.SetAllowance(true, 300, 0.003, 0.3, 0.25);
		}
		Uncorrected = uncorrected;
	}
}

//! Native wheel/skid solvers require deck-relative velocities. CBM_DeckCarryHook subtracts
//! the deck motion before vehicle systems and restores it before physics integrates.
//! Settled bodies use breakable friction joints; cargo also needs a collision-free support.
//! The server publishes held poses and cargo release motion for client presentation.
class CBM_FlightDeckComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Log detailed runtime events for diagnostics.", category: "Debug")]
	protected bool m_bDebugLogging;

	static const int SEARCH_STEPS = 10;
	static const float DECK_TRACE_METRES = 4;
	static const float CARGO_TRACE_METRES = 2.5;
	//! Smaller props use native contacts only.
	static const float CARGO_MIN_MASS_KG = 50;
	//! Lock after remaining within STILL_METRES for STILL_SECONDS: free bodies drift up to 5 cm/s on a
	//! moving deck and must lock, while a vehicle creeping at 8 cm/s under power must stay free.
	static const float STILL_SECONDS = 1;
	static const float STILL_METRES = 0.07;
	static const float RELEASE_COOLDOWN_SECONDS = 1;
	static const float RISE_METRES = 0.1;
	//! No native joint-break callback: detect slip, heading change or lift instead.
	static const float SLIP_METRES = 0.05;
	static const float TURN_RADIANS = 0.02;
	static const float TILT_RADIANS = 0.005;
	//! Let soft helicopter gear settle before locking tilt.
	static const float STILL_RADIANS = 0.001;
	//! Teleport threshold between physics steps.
	static const float MOVED_METRES = 0.01;
	//! Exact zero makes the solver skip axes on zero-error steps.
	static const float LOCKED_LIMIT = 0.000001;
	//! Lead acceleration by two steps: the tyre solver removes only half the slip.
	static const float CARRY_LEAD = 2;
	//! Ignore rest noise, but wake for 1 cm/s travel or equivalent turn at a 100 m deck radius.
	static const float WAKE_SPEED = 0.01;
	static const float WAKE_TURN = 0.0001;
	//! Spring reaches break force before the SLIP_METRES / TURN_RADIANS detector.
	static const float ROLLING_SPRING_METRES = 0.02;
	static const float CARGO_SPRING_METRES = 0.04;
	static const float SPRING_RADIANS = 0.01;
	//! Spring return rates in 1/s, converted to native motor damping in SetSpring.
	static const float ROLLING_RETURN_RATE = 3;
	static const float CARGO_RETURN_RATE = 3;
	//! Approximately critical damping: 2 * sqrt(friction * gravity / spring reach).
	static const float CARGO_DAMPING_RATE = 26;
	//! Evenly spaced rows keep directional break-force variation below 4%.
	static const int CARGO_SPRING_ROWS = 4;

	static const float SOLVER_ITERATIONS = 10;
	//! RISE_METRES releases the hold before the support reaches this limit.
	static const float SUPPORT_RISE_METRES = 1;
	static const float GRAVITY = 9.81;
	//! Smooth remote pose/velocity updates before using them for carry.
	static const float PROXY_TURN_SECONDS = 0.2;
	static const float MAX_PROXY_TURN_ACCELERATION = 1;
	//! A hitch must not grant a larger rate change than one normal physics step.
	static const float MAX_PROXY_TURN_STEP_SECONDS = 0.0166667;
	static const float PROXY_ACCELERATION_SECONDS = 0.5;
	static const int MISSED_EVENTS = 2;
	//! A car is not held again this long after its driver last used a control.
	static const float DRIVER_IDLE_SECONDS = 1;
	//! A driver's machine reports the use of a control above CONTROL_INTENT this often.
	static const float REPORT_SECONDS = 0.5;
	static const float CONTROL_INTENT = 0.1;
	//! Upper bound on relative float spacing; larger motion is a physical push.
	static const float FLOAT_SPACING = 0.00000012;
	static const float ROUNDING_SLACK_METRES = 0.000001;
	//! Publish the zero-weight endpoint before removing a departed observer track.
	static const float DEPARTURE_SECONDS = 1.25;
	//! Frames of ship poses the server keeps, covering a client's playback delay.
	static const int HISTORY_POSES = 120;

	[Attribute("1", UIWidgets.CheckBox, "Carry the vehicles standing on the deck in the ship's velocity frame.")]
	protected bool m_bCarryVehicles;

	[Attribute("1", UIWidgets.CheckBox, "Preserve cargo contact and hold settled cargo and carried vehicles with breakable friction joints.")]
	protected bool m_bHoldCargo;

	[Attribute("0.7", UIWidgets.Slider, "Cargo hold force as a fraction of weight. Default matches metal.physmat; zero disables cargo holds.", "0 2 0.05")]
	protected float m_fCargoFriction;

	[Attribute("0.3", UIWidgets.Slider, "Hold along rolling wheels as a fraction of vehicle weight. Drive or thrust exceeding this breaks the hold.", "0 1 0.01")]
	protected float m_fRollingHold;

	protected static bool s_bCarryDisabled;
	protected static bool s_bLockDisabled;
	protected static bool s_bDeckDisabled;
	protected static ref array<CBM_FlightDeckComponent> s_aDecks;
	//! One list for all decks: a vehicle has one pilot.
	protected static ref array<ref CBM_DeckPilotedVehicle> s_aPiloted = {};
	//! This client's frame time its physics has not yet stepped through, and its physics step, in ms.
	protected static float s_fUnsimulated;
	protected static float s_fStepMs;

	protected ref array<ref CBM_DeckCarriedVehicle> m_aCarried = {};
	protected ref array<ref CBM_DeckHeldCargo> m_aCargo = {};
	protected ref array<IEntity> m_aCandidates = {};
	protected int m_iStep;
	protected IEntity m_TraceVehicle;
	//! Last physics centre and accumulated integration-rounding error.
	protected vector m_vShipCentre;
	protected bool m_bShipCentreKnown;
	protected vector m_vShipRounding;
	//! Shared velocity correction applied only during integration.
	protected vector m_vRoundingTrim;
	protected vector m_vLastRoundingTrim;
	protected ref array<IEntity> m_aTrimmed = {};
	//! Remote proxies miss entity events; world hooks step them after MISSED_EVENTS.
	protected bool m_bPostEventSeen;
	protected int m_iPostEventsMissed;
	protected ref RandomGenerator m_RoundingDither = new RandomGenerator();
	protected vector m_vBoundsMin;
	protected vector m_vBoundsMax;
	protected bool m_bShipSimulated;
	protected CBM_FloodingComponent m_Flooding;
	protected CBM_ShipMotionComponent m_Motion;
	protected SCR_DamageManagerComponent m_Damage;
	protected bool m_bWreckReleased;
	//! Smoothed remote motion and the previous sample.
	protected vector m_vProxyTurn;
	protected vector m_vProxyAcceleration;
	protected vector m_vProxyVelocity;
	protected vector m_vProxyPose[4];
	protected bool m_bProxyKnown;
	protected float m_fProxyTurnSeconds;
	protected float m_fProxyYawRate;
	protected int m_iLastReportTick = -1;
	//! Server: the ship poses of recent frames, to rebuild the frame a pilot's client shows.
	protected WorldTimestamp m_PoseBase;
	protected ref array<float> m_aPoseTimes;
	protected ref array<float> m_aPoses;
	//! Deck bodies played on the same timeline as the ship.
	protected ref array<RplId> m_aHeldIds = {};
	protected ref array<vector> m_aHeldPlaces = {};
	protected ref array<RplId> m_aSupportedIds = {};
	protected ref array<float> m_aHeldWeights = {};
	protected ref array<vector> m_aHeldVelocities = {};
	protected ref array<vector> m_aHeldTurns = {};
	protected ref map<RplId, ref CBM_DeckPlaybackBlend> m_PlaybackBlends = new map<RplId, ref CBM_DeckPlaybackBlend>();
	//! Last release of cargo without movement replication: four pose rows, linear and angular
	//! velocity, all in the ship's frame. Retained until held again or deleted so a coalesced update
	//! cannot remove a client's hold without supplying the motion needed to resume its physics.
	[RplProp()]
	protected ref array<RplId> m_aReleasedIds = {};
	[RplProp()]
	protected ref array<vector> m_aReleasedStates = {};
	//! Resolved client copies and bodies whose local simulation is suspended.
	protected ref array<IEntity> m_aHeldBodies = {};
	protected ref array<IEntity> m_aContactChildren = {};
	protected ref array<IEntity> m_aStopped = {};
	protected static ref array<string> s_aCarControls = {"CarThrust", "CarBrake", "CarSteering"};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		if (!m_bCarryVehicles && !m_bHoldCargo)
			return;
		m_Flooding = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
		m_Motion = CBM_ShipMotionComponent.Cast(owner.FindComponent(CBM_ShipMotionComponent));
		m_Damage = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));

		if (!HasWorldSystems(owner.GetWorld()))
		{
			Print(string.Format("CBM_DECK event=carry_hook_missing ship=%1: the world's systems config lacks FuelConsumptionSystem or FireDamageSystem, whose points in each physics step the flight deck runs in", owner.GetName()), LogLevel.ERROR);
			m_bCarryVehicles = false;
			m_bHoldCargo = false;
			return;
		}

		SetEventMask(owner, EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
		if (!s_aDecks)
			s_aDecks = {};

		s_aDecks.Insert(this);
	}

	static bool HasWorldSystems(World world)
	{
		return world && ChimeraWorld.CastFrom(world) && world.FindSystem(FuelConsumptionSystem) && world.FindSystem(FireDamageSystem);
	}

	//! Before native vehicle systems, on every physics step.
	static void TakeCarryShifts(World world)
	{
		if (!s_aDecks || s_bDeckDisabled)
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && deck.GetOwner().GetWorld() == world)
				deck.TakeShifts();
		}
	}

	//! After native vehicle systems, before integration.
	static void RestoreProxyCarry(World world, float timeSlice)
	{
		if (!s_aDecks || s_bDeckDisabled)
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (!deck || !deck.GetOwner() || deck.GetOwner().GetWorld() != world)
				continue;

			foreach (CBM_DeckCarriedVehicle carried : deck.m_aCarried)
			{
				deck.Restore(carried, timeSlice);
			}
		}
	}

	//! World hook substitutes for missing remote-proxy POSTSIMULATE events.
	static void StepProxyDecks(World world, float timeSlice)
	{
		if (!s_aDecks || s_bDeckDisabled)
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && deck.GetOwner().GetWorld() == world)
				deck.StepProxy(timeSlice);
		}
	}

	protected void StepProxy(float timeSlice)
	{
		if (m_bPostEventSeen)
		{
			m_bPostEventSeen = false;
			m_iPostEventsMissed = 0;
			return;
		}

		if (m_iPostEventsMissed < MISSED_EVENTS)
		{
			m_iPostEventsMissed++;
			return;
		}

		PostStep(GetOwner(), timeSlice);
	}

	protected void TakeShifts()
	{
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			IEntity vehicle = carried.Entity;
			if (vehicle && !vehicle.IsDeleted() && vehicle.GetPhysics())
			{
				bool simulated = IsSimulatedHere(vehicle);
				if (Replication.IsClient() && simulated && !carried.WasSimulated && vehicle.FindComponent(NwkMovementComponent))
					InheritPlaybackMotion(vehicle);
				carried.WasSimulated = simulated;
			}
			if (vehicle && !vehicle.IsDeleted() && vehicle.GetPhysics() && carried.CarriedSteps == 0 && m_bCarryVehicles && !s_bCarryDisabled && IsSimulatedHere(vehicle))
			{
				RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
				if (StandsOnDeck(GetOwner(), vehicle, carried.Simulation) || (replication && m_aSupportedIds.Contains(replication.Id())))
					PrimeCarry(carried, 0);
			}
			if (!carried.Pending)
				continue;

			carried.Pending = false;
			if (!vehicle || vehicle.IsDeleted() || carried.Applied)
				continue;

			Physics physics = vehicle.GetPhysics();
			if (!physics || !IsSimulatedHere(vehicle))
				continue;

			// Pending carry belongs to a moving deck; wake before the native wheel solver runs.
			physics.SetActive(ActiveState.ACTIVE);
			physics.SetVelocity(physics.GetVelocity() - carried.Shift);
			physics.SetAngularVelocity(physics.GetAngularVelocity() - carried.TurnShift);
			carried.Applied = true;
		}
	}

	//! Native ownership starts with zero velocity. Preserve the motion of the displayed deck vehicle.
	protected void InheritPlaybackMotion(IEntity body)
	{
		RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
		if (!replication || !m_aSupportedIds.Contains(replication.Id()))
			return;
		int index = m_aHeldIds.Find(replication.Id());
		if (index < 0 || index >= m_aHeldVelocities.Count())
			return;
		Physics physics = body.GetPhysics();
		vector turn = GetOwner().VectorToParent(m_aHeldTurns[index]);
		vector velocity = GetOwner().VectorToParent(m_aHeldVelocities[index]) + Cross(turn, body.VectorToParent(physics.GetCenterOfMass()));
		physics.SetVelocity(DeckVelocityAt(body.CoordToParent(physics.GetCenterOfMass())) + velocity);
		physics.SetAngularVelocity(DeckTurn() + turn);
	}

	static void SetCarryDisabled(bool disabled)
	{
		s_bCarryDisabled = disabled;
	}

	static void SetLockDisabled(bool disabled)
	{
		s_bLockDisabled = disabled;
	}

	static void SetDeckDisabled(bool disabled)
	{
		s_bDeckDisabled = disabled;
		if (!s_aDecks)
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (!deck || !deck.GetOwner())
				continue;

			if (disabled)
			{
				deck.LetGoOfAll(deck.GetOwner(), "deck_disabled");
				deck.ClearEventMask(deck.GetOwner(), EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
			}
			else
				deck.SetEventMask(deck.GetOwner(), EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
		}
	}

	bool IsCarrying(IEntity vehicle)
	{
		CBM_DeckCarriedVehicle carried = Find(vehicle);
		return carried && carried.CarriedSteps > 0;
	}

	static bool OnSameDeck(IEntity first, IEntity second)
	{
		if (!s_aDecks)
			return false;
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.HasDeckBody(first) && deck.HasDeckBody(second))
				return true;
		}
		return false;
	}

	protected bool HasDeckBody(IEntity body)
	{
		return body && (body == GetOwner() || m_aCandidates.Contains(body) || IsShown(body));
	}

	//! The deck a dynamic body other than its ship is on.
	static CBM_FlightDeckComponent DeckOf(IEntity body)
	{
		Physics physics;
		if (body)
			physics = body.GetPhysics();
		if (!physics || !physics.IsDynamic() || !s_aDecks || s_bDeckDisabled)
			return null;
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && body != deck.GetOwner() && deck.HasDeckBody(body))
				return deck;
		}
		return null;
	}

	//! Add this to a velocity sampled between TakeShifts and Restore to recover world motion.
	vector GetAppliedShift(IEntity vehicle)
	{
		CBM_DeckCarriedVehicle carried = Find(vehicle);
		if (!carried || !carried.Applied)
			return vector.Zero;

		return carried.Shift;
	}

	static bool HasDeck(World world)
	{
		if (!s_aDecks || s_bDeckDisabled)
			return false;
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && deck.GetOwner().GetWorld() == world)
				return true;
		}
		return false;
	}

	static CBM_FlightDeckComponent DeckBelow(IEntity vehicle)
	{
		if (!s_aDecks || s_bDeckDisabled || !vehicle)
			return null;
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && deck.m_aCandidates.Contains(vehicle) && deck.ShipBelow(deck.GetOwner(), vehicle, DECK_TRACE_METRES))
				return deck;
		}
		return null;
	}

	bool IsLocked(IEntity body)
	{
		CBM_DeckHeldCargo cargo = FindCargo(body);
		return cargo && cargo.Locked;
	}

	vector GetLastRoundingTrim()
	{
		return m_vLastRoundingTrim;
	}

	bool IsHoldingCargo(IEntity body)
	{
		CBM_DeckHeldCargo cargo = FindCargo(body);
		return cargo && cargo.Steps > 0;
	}

	float GetHoldForce(IEntity body)
	{
		CBM_DeckHeldCargo cargo = FindCargo(body);
		if (!cargo || !cargo.Locked)
			return 0;

		return cargo.HoldN;
	}

	float GetRollingHoldForce(IEntity body)
	{
		CBM_DeckHeldCargo cargo = FindCargo(body);
		if (!cargo || !cargo.Locked)
			return 0;

		return cargo.RollingHoldN;
	}

	float GetCargoFriction()
	{
		return m_fCargoFriction;
	}

	float GetRollingHold()
	{
		return m_fRollingHold;
	}

	string GetLastRelease(IEntity body)
	{
		CBM_DeckHeldCargo cargo = FindCargo(body);
		if (!cargo)
			return string.Empty;

		return cargo.LastRelease;
	}

	string GetLastReleaseDetails(IEntity body)
	{
		CBM_DeckHeldCargo cargo = FindCargo(body);
		if (!cargo)
			return string.Empty;

		return cargo.LastReleaseDetails;
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			Restore(carried, timeSlice);
		}

		FreeMovedCargo(owner);
		TrimRounding(owner, timeSlice);
	}

	//! Release teleported cargo before its unbreakable support can pull it back.
	protected void FreeMovedCargo(IEntity owner)
	{
		Physics ship = owner.GetPhysics();
		if (!ship)
			return;

		foreach (CBM_DeckHeldCargo cargo : m_aCargo)
		{
			if (!cargo.Locked || !cargo.SupportJoint)
				continue;

			IEntity body = cargo.Entity;
			if (!body || body.IsDeleted() || !body.GetPhysics())
				continue;

			float moved = vector.Distance(ShipLocal(ship, WorldCentreOfMass(body.GetPhysics())), cargo.StepLocal);
			if (moved > MOVED_METRES)
			{
				string details;
				if (m_bDebugLogging)
					details = string.Format("moved=%1", moved.ToString(-1, 3));
				UnlockCargo(owner, cargo, "moved", details);
			}
		}
	}

	//! Shared dither prevents biased float rounding from slowly separating deck and cargo.
	protected void TrimRounding(IEntity owner, float timeSlice)
	{
		// Keep carrying vehicles during sinking, without injecting motion into the wreck.
		if (m_Damage && m_Damage.IsDestroyed())
			return;
		if (!m_bShipCentreKnown || timeSlice <= 0)
			return;
		if (!IsDeckMoving())
			return;
		if (m_Motion && m_Motion.IsEnabled() && m_Motion.GetAppliedDamping()[0] >= 1)
			return;

		vector dither;
		for (int axis = 0; axis < 3; axis++)
		{
			float reach = Math.Max(Math.AbsFloat(m_vBoundsMin[axis]), Math.AbsFloat(m_vBoundsMax[axis]));
			dither[axis] = (m_RoundingDither.RandFloat01() - 0.5) * FloatSpacing(reach);
		}

		m_vRoundingTrim = (dither - m_vShipRounding) * (1.0 / timeSlice);
		Trim(owner, timeSlice);
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			if (carried.CarriedSteps > 0)
				Trim(carried.Entity, timeSlice);
		}

		foreach (CBM_DeckHeldCargo cargo : m_aCargo)
		{
			if (cargo.Steps > 0)
				Trim(cargo.Entity, timeSlice);
		}
	}

	protected void Trim(IEntity body, float timeSlice)
	{
		if (!body || body.IsDeleted() || m_aTrimmed.Contains(body))
			return;

		Physics physics = body.GetPhysics();
		if (!physics || !physics.IsActive())
			return;

		vector trim = m_vRoundingTrim;
		if (body == GetOwner() && m_Motion && m_Motion.IsEnabled())
		{
			// Integration damps this temporary velocity too; remove exactly what survives it.
			float damping = m_Motion.GetAppliedDamping()[0];
			if (damping > 0 && damping < 1) trim *= 1 / Math.Pow(1 - damping, timeSlice);
		}
		physics.SetVelocity(physics.GetVelocity() + trim);
		m_aTrimmed.Insert(body);
	}

	//! The spacing of floats at a value: 2^-23 of the power of two at or below it.
	protected static float FloatSpacing(float value)
	{
		if (value < 1)
			return FLOAT_SPACING;

		return Math.Pow(2, Math.Floor(Math.Log2(value)) - 23);
	}

	//! Remove the integration-only trim, then measure rounding rather than collision motion.
	protected void TrackRounding(IEntity owner, Physics ship, float timeSlice)
	{
		foreach (IEntity body : m_aTrimmed)
		{
			if (body && !body.IsDeleted() && body.GetPhysics() && body.GetPhysics().IsActive())
				body.GetPhysics().SetVelocity(body.GetPhysics().GetVelocity() - m_vRoundingTrim);
		}

		vector trim = m_vRoundingTrim;
		m_vLastRoundingTrim = trim;
		m_aTrimmed.Clear();
		m_vRoundingTrim = vector.Zero;
		if (!IsSimulatedHere(owner) || !IsDeckMoving())
		{
			// Resting decks do not apply trim; do not bank rounding error for their next movement.
			m_vShipRounding = vector.Zero;
			m_bShipCentreKnown = false;
			return;
		}

		vector centre = WorldCentreOfMass(ship);
		if (m_bShipCentreKnown)
		{
			// The step integrated the ship's own velocity and the trim.
			vector rounding = centre - m_vShipCentre - (ship.GetVelocity() + trim) * timeSlice;
			bool rounded = true;
			for (int axis = 0; axis < 3; axis++)
			{
				float spacing = Math.Max(Math.AbsFloat(centre[axis]), Math.AbsFloat(m_vShipCentre[axis])) * FLOAT_SPACING;
				if (Math.AbsFloat(rounding[axis]) > spacing + ROUNDING_SLACK_METRES)
					rounded = false;
			}

			if (rounded)
				m_vShipRounding = m_vShipRounding + trim * timeSlice + rounding;
			else
				m_vShipRounding = vector.Zero;
		}

		m_vShipCentre = centre;
		m_bShipCentreKnown = true;
	}

	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		m_bPostEventSeen = true;
		PostStep(owner, timeSlice);
	}

	protected void PostStep(IEntity owner, float timeSlice)
	{
		TrackLandings(owner, timeSlice);
		if (m_bWreckReleased) return;
		Physics ship = owner.GetPhysics();
		if (!ship || timeSlice <= 0)
			return;

		TrackRounding(owner, ship, timeSlice);
		if (m_Flooding && m_Flooding.IsWreckSettled())
		{
			LetGoOfAll(owner, "wreck_settled");
			m_bWreckReleased = true;
			m_aCandidates.Clear();
			if (!Replication.IsClient())
			{
				vector transform[4];
				owner.GetWorldTransform(transform);
				CBM_DeckPose released = new CBM_DeckPose();
				CaptureDeckPose(transform, released, null, 0);
			}
			ClearEventMask(owner, EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE);
			return;
		}
		m_bShipSimulated = IsSimulatedHere(owner);
		TrackProxy(ship, timeSlice);
		m_iStep++;
		if (m_iStep % SEARCH_STEPS == 1)
			SearchCandidates(owner);

		if (m_bHoldCargo)
			HoldCargo(owner, ship, timeSlice);

		if (m_bCarryVehicles)
			CarryVehicles(owner, ship, timeSlice);
	}

	//! A held car is freed by its driver's controls. The server does not read them: the driver's own
	//! machine reports their use, and the car stays that driver's to simulate throughout.
	protected void ReportDriving()
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (!character)
			return;
		Vehicle vehicle;
		foreach (IEntity candidate : m_aCandidates)
		{
			if (PilotOf(candidate) == character)
			{
				vehicle = Vehicle.Cast(candidate);
				break;
			}
		}

		if (!vehicle || !vehicle.FindComponent(VehicleWheeledSimulation))
			return;
		InputManager inputs = GetGame().GetInputManager();
		bool used;
		foreach (string control : s_aCarControls)
			used = used || Math.AbsFloat(inputs.GetActionValue(control)) > CONTROL_INTENT;
		// Clipped client frames must not stretch the reports past the server's delay before holding again.
		int now = System.GetTickCount();
		if (!used || (m_iLastReportTick >= 0 && now - m_iLastReportTick < REPORT_SECONDS * 1000))
			return;
		m_iLastReportTick = now;
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (controller)
			controller.CBM_ReportDeckDriving(vehicle);
	}

	protected static IEntity PilotOf(IEntity vehicle)
	{
		Vehicle controlled = Vehicle.Cast(vehicle);
		if (!controlled || !controlled.GetVehicleController())
			return null;

		BaseCompartmentSlot slot = controlled.GetVehicleController().GetPilotCompartmentSlot();
		if (!slot)
			return null;

		return slot.GetOccupant();
	}

	protected static int PilotPlayer(IEntity vehicle)
	{
		IEntity pilot = PilotOf(vehicle);
		if (!pilot)
			return 0;

		return GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(pilot);
	}

	//! A driver's use of the controls, reported by their own machine: the deck lets go of their car.
	static void FreeForDriver(IEntity vehicle, int player)
	{
		if (!s_aDecks || !vehicle || player <= 0 || PilotPlayer(vehicle) != player)
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			CBM_DeckHeldCargo cargo;
			if (deck)
				cargo = deck.FindCargo(vehicle);
			if (!cargo)
				continue;

			cargo.DrivenAt = deck.GetOwner().GetWorld().GetWorldTime() / 1000;
			if (cargo.Locked && VehicleWheeledSimulation.Cast(cargo.Simulation))
				deck.UnlockCargo(deck.GetOwner(), cargo, "driver_input", "");
		}
	}

	//! Client frame and physics-step accounting for the pilot's hand-over.
	static void CountFrame(float seconds)
	{
		if (!Replication.IsClient())
			return;
		s_fUnsimulated += seconds * 1000;
		// A hitch the physics never steps through must not leave a standing remainder.
		if (s_fUnsimulated > 100)
			s_fUnsimulated = 0;
	}

	static void CountStep(float seconds)
	{
		if (!Replication.IsClient())
			return;
		s_fStepMs = seconds * 1000;
		s_fUnsimulated -= s_fStepMs;
		if (s_fUnsimulated < -1)
			s_fUnsimulated = 0;
	}

	protected static CBM_DeckPilotedVehicle FindPiloted(IEntity vehicle, bool create)
	{
		foreach (CBM_DeckPilotedVehicle piloted : s_aPiloted)
		{
			if (piloted.Entity == vehicle)
				return piloted;
		}
		if (!create)
			return null;
		NwkCarMovementComponent car = NwkCarMovementComponent.Cast(vehicle.FindComponent(NwkCarMovementComponent));
		NwkHeliMovementComponent helicopter = NwkHeliMovementComponent.Cast(vehicle.FindComponent(NwkHeliMovementComponent));
		if (!car && !helicopter)
			return null;
		CBM_DeckPilotedVehicle added = new CBM_DeckPilotedVehicle();
		added.Entity = vehicle;
		added.Simulation = VehicleBaseSimulation.Cast(vehicle.FindComponent(VehicleBaseSimulation));
		added.Car = car;
		added.Helicopter = helicopter;
		s_aPiloted.Insert(added);
		return added;
	}

	//! After each frame's physics: a pilot's client reports, the server follows and sets
	//! correction limits.
	static void UpdatePiloted(World world)
	{
		if (!s_aDecks)
			return;
		bool client = Replication.IsClient();
		if (!client)
		{
			foreach (CBM_FlightDeckComponent deck : s_aDecks)
			{
				if (deck && deck.GetOwner() && deck.GetOwner().GetWorld() == world)
					deck.RecordShipPose();
			}
		}
		float now = world.GetWorldTime() / 1000;
		for (int index = s_aPiloted.Count() - 1; index >= 0; index--)
		{
			CBM_DeckPilotedVehicle piloted = s_aPiloted[index];
			IEntity body = piloted.Entity;
			if (!body || body.IsDeleted())
			{
				s_aPiloted.Remove(index);
				continue;
			}
			if (body.GetWorld() != world)
				continue;
			if (client)
			{
				if (piloted.Mine && piloted.Deck)
					piloted.Deck.ReportFlight(piloted, now);
				continue;
			}
			if (piloted.Flight)
			{
				if (piloted.Deck && piloted.Deck.ApplyFlight(piloted))
					piloted.FollowedAt = now;
				piloted.Flight = null;
			}
			piloted.SetUncorrected(now - piloted.SupportedAt < CBM_DeckPilotedVehicle.RELEASE_SECONDS || now - piloted.FollowedAt < CBM_DeckPilotedVehicle.STALE_SECONDS);
		}
	}

	protected void SetFlying(CBM_DeckPilotedVehicle piloted, bool flying)
	{
		if (flying == piloted.Flying)
			return;
		piloted.Flying = flying;
		if (flying)
		{
			piloted.Deck = this;
			piloted.ClearSince = GetOwner().GetWorld().GetWorldTime() / 1000;
		}
		if (m_bDebugLogging)
			Print(string.Format("CBM_DECK event=pilot_flight ship=%1 vehicle=%2 flying=%3", GetOwner().GetName(), Describe(piloted.Entity), flying), LogLevel.NORMAL);
	}

	//! The deck track shows the server's copy a playback delay late. Once it reports the pilot's
	//! vehicle off the deck, the pilot's own simulation continues from that pose until it lands.
	protected void TrackFlight(IEntity owner, CBM_DeckPilotedVehicle piloted, RplId id, bool mine, float now)
	{
		piloted.Mine = mine;
		if (mine && !piloted.Flying)
			piloted.Deck = this;
		if (!mine || StandsOnDeck(owner, piloted.Entity, piloted.Simulation))
		{
			piloted.UnsupportedSince = -1;
			if (piloted.Deck == this)
				SetFlying(piloted, false);
			return;
		}
		if (piloted.Flying)
			return;
		// A vehicle standing on anything else keeps its native simulation.
		if (m_aSupportedIds.Contains(id) || piloted.Simulation.HasAnyGroundContact())
		{
			piloted.UnsupportedSince = -1;
			return;
		}
		if (piloted.UnsupportedSince < 0)
			piloted.UnsupportedSince = now;
		if (now - piloted.UnsupportedSince >= CBM_DeckPilotedVehicle.HANDOVER_SECONDS && WorldShare(piloted.Entity) < 1)
			SetFlying(piloted, true);
	}

	//! The last track placement before the pilot's own simulation takes the vehicle on.
	protected void HandOver(IEntity owner, IEntity body, CBM_DeckPilotedVehicle piloted, int index, CBM_DeckPlaybackBlend blend)
	{
		Physics physics = body.GetPhysics();
		vector ship[4], local[4], target[4];
		owner.GetWorldTransform(ship);
		for (int row = 0; row < 4; row++)
			local[row] = m_aHeldPlaces[index * 4 + row];
		Math3D.MatrixMultiply4(ship, local, target);
		vector velocity = physics.GetVelocity();
		if (piloted.Measured && index < m_aHeldVelocities.Count())
		{
			// Continue the motion the track was drawing; the local simulation has run ahead of it.
			vector turn = owner.VectorToParent(m_aHeldTurns[index]);
			velocity = piloted.DeckVelocity + owner.VectorToParent(m_aHeldVelocities[index]) + Cross(turn, body.VectorToParent(physics.GetCenterOfMass()));
			physics.SetVelocity(velocity);
			physics.SetAngularVelocity(piloted.DeckTurn + turn);
		}
		// The engine draws a body it simulates one physics step behind the frame; the track drew
		// this one on the frame. Offset the body by the difference so its drawn pose continues.
		float lead = Math.Clamp(s_fStepMs - s_fUnsimulated, -2 * s_fStepMs, s_fStepMs) / 1000;
		target[3] = target[3] + velocity * lead;
		body.SetWorldTransform(target);
		body.Update();
		blend.Placed = false;
	}

	//! The pilot's pose is measured and reported in the frame of the ship this client draws.
	protected void ReportFlight(CBM_DeckPilotedVehicle piloted, float now)
	{
		IEntity ship = GetOwner();
		IEntity body = piloted.Entity;
		RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
		SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		Physics physics = body.GetPhysics();
		if (!ship || !ship.GetPhysics() || !physics || !replication || !replication.IsOwner() || !player)
		{
			piloted.Mine = false;
			piloted.ShipBeforeKnown = false;
			SetFlying(piloted, false);
			return;
		}
		float share = WorldShare(body);
		if (share < 1)
			piloted.ClearSince = now;
		else if (!piloted.Flying || now - piloted.ClearSince > CBM_DeckPilotedVehicle.CLEAR_SECONDS)
		{
			// The copies agree in the world again; native correction resumes.
			SetFlying(piloted, false);
			piloted.Deck = null;
			piloted.ShipBeforeKnown = false;
			return;
		}
		vector shipPose[4], bodyPose[4], local[4];
		ship.GetWorldTransform(shipPose);
		body.GetWorldTransform(bodyPose);
		// Measure against the ship as drawn, over the time its drawn pose advanced: the deck's own
		// estimate of a remote ship's turn is not exact.
		WorldTimestamp shown = ChimeraWorld.CastFrom(ship.GetWorld()).GetServerTimestamp();
		CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(ship.FindComponent(CBM_ShipPlaybackComponent));
		if (playback)
			shown = playback.ShownMoment();
		float span;
		if (piloted.ShipBeforeKnown)
			span = shown.DiffMilliseconds(piloted.ShipMomentBefore) / 1000;
		if (span > 0.001 && span < 0.25)
		{
			vector centre = body.CoordToParent(physics.GetCenterOfMass());
			piloted.DeckVelocity = (centre - centre.InvMultiply4(shipPose).Multiply4(piloted.ShipBefore)) * (1 / span);
			piloted.DeckTurn = vector.Zero;
			for (int row = 0; row < 3; row++)
				piloted.DeckTurn = piloted.DeckTurn + Cross(piloted.ShipBefore[row], shipPose[row]) * (0.5 / span);
			piloted.RelativeVelocity = (physics.GetVelocity() - piloted.DeckVelocity).InvMultiply3(shipPose);
			piloted.RelativeTurn = (physics.GetAngularVelocity() - piloted.DeckTurn).InvMultiply3(shipPose);
			piloted.MeasuredAt = now;
		}
		// A frame without a physics step can leave the stepped ship where it was.
		if (!piloted.ShipBeforeKnown || span != 0)
		{
			Math3D.MatrixCopy(shipPose, piloted.ShipBefore);
			piloted.ShipMomentBefore = shown;
			piloted.ShipBeforeKnown = true;
		}
		piloted.Measured = piloted.MeasuredAt >= 0 && now - piloted.MeasuredAt < 0.25;
		if (!piloted.Flying || !piloted.Measured || now - piloted.SentAt < CBM_DeckPilotedVehicle.SEND_SECONDS)
			return;
		piloted.SentAt = now;
		Math3D.MatrixInvMultiply4(shipPose, bodyPose, local);
		array<float> state = {};
		CBM_ShipPlaybackComponent.PackPose(local, state);
		for (int axis = 0; axis < 3; axis++)
			state.Insert(piloted.RelativeVelocity[axis]);
		for (int part = 0; part < 3; part++)
			state.Insert(piloted.RelativeTurn[part]);
		state.Insert(share);
		player.CBM_ReportDeckFlight(ship, body, shown, state);
	}

	static void ReceiveFlight(IEntity ship, IEntity body, int player, WorldTimestamp moment, array<float> state)
	{
		if (Replication.IsClient() || !ship || !body || !state || state.Count() != 14 || PilotPlayer(body) != player)
			return;
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.Cast(ship.FindComponent(CBM_FlightDeckComponent));
		if (!deck)
			return;
		CBM_DeckPilotedVehicle piloted = FindPiloted(body, true);
		if (!piloted)
			return;
		piloted.Deck = deck;
		piloted.Flight = state;
		piloted.FlightMoment = moment;
	}

	//! Place the server's copy where its pilot flies: against this ship near the deck, easing to
	//! the pilot's own world pose as the vehicle clears the ship.
	protected bool ApplyFlight(CBM_DeckPilotedVehicle piloted)
	{
		IEntity owner = GetOwner();
		IEntity body = piloted.Entity;
		array<float> state = piloted.Flight;
		Physics physics = body.GetPhysics();
		if (!physics || !owner.GetPhysics())
			return false;
		vector frame[4], shown[4], local[4], target[4];
		owner.GetWorldTransform(frame);
		float share = Math.Clamp(state[13], 0, 1);
		if (share > 0 && ShipPoseAt(piloted.FlightMoment, shown))
		{
			array<float> poses = {};
			CBM_ShipPlaybackComponent.PackPose(frame, poses);
			CBM_ShipPlaybackComponent.PackPose(shown, poses);
			CBM_ShipPlaybackComponent.BlendPose(poses, 0, poses, 1, share, frame);
		}
		CBM_ShipPlaybackComponent.BlendPose(state, 0, state, 0, 0, local);
		Math3D.MatrixMultiply4(frame, local, target);
		if (vector.DistanceSq(body.GetOrigin(), target[3]) > CBM_DeckPilotedVehicle.FOLLOW_METRES * CBM_DeckPilotedVehicle.FOLLOW_METRES)
			return false;
		CBM_DeckHeldCargo hold = FindCargo(body);
		if (hold && hold.Locked)
			UnlockCargo(owner, hold, "pilot_flight", "");
		body.SetWorldTransform(target);
		body.Update();
		vector velocity = Vector(state[7], state[8], state[9]);
		vector turn = Vector(state[10], state[11], state[12]);
		physics.SetVelocity(DeckVelocityAt(body.CoordToParent(physics.GetCenterOfMass())) + velocity.Multiply3(frame));
		physics.SetAngularVelocity(DeckTurn() + turn.Multiply3(frame));
		physics.SetActive(ActiveState.ACTIVE);
		return true;
	}

	protected void RecordShipPose()
	{
		WorldTimestamp stamp = ChimeraWorld.CastFrom(GetOwner().GetWorld()).GetServerTimestamp();
		// Float milliseconds stay precise only near their base.
		if (!m_aPoseTimes || stamp.DiffMilliseconds(m_PoseBase) > 600000)
		{
			m_aPoseTimes = {};
			m_aPoses = {};
			m_PoseBase = stamp;
		}
		float time = stamp.DiffMilliseconds(m_PoseBase);
		int count = m_aPoseTimes.Count();
		if (count > 0 && time <= m_aPoseTimes[count - 1])
			return;
		vector transform[4];
		GetOwner().GetWorldTransform(transform);
		m_aPoseTimes.Insert(time);
		CBM_ShipPlaybackComponent.PackPose(transform, m_aPoses);
		if (count < HISTORY_POSES)
			return;
		m_aPoseTimes.RemoveOrdered(0);
		for (int part = 0; part < 7; part++)
			m_aPoses.RemoveOrdered(0);
	}

	protected bool ShipPoseAt(WorldTimestamp moment, out vector transform[4])
	{
		if (!m_aPoseTimes || m_aPoseTimes.Count() < 2)
			return false;
		int last = m_aPoseTimes.Count() - 1;
		float time = Math.Clamp(moment.DiffMilliseconds(m_PoseBase), m_aPoseTimes[0], m_aPoseTimes[last]);
		int index = last - 1;
		while (index > 0 && m_aPoseTimes[index] > time)
			index--;
		float share = (time - m_aPoseTimes[index]) / (m_aPoseTimes[index + 1] - m_aPoseTimes[index]);
		CBM_ShipPlaybackComponent.BlendPose(m_aPoses, index, m_aPoses, index + 1, share, transform);
		return true;
	}

	//! 0 within NEAR_METRES of the ship's bounds, 1 from CLEAR_METRES beyond that.
	protected float WorldShare(IEntity body)
	{
		vector mins, maxs;
		GetOwner().GetBounds(mins, maxs);
		vector place = GetOwner().CoordToLocal(body.GetOrigin());
		float clear;
		for (int axis = 0; axis < 3; axis++)
		{
			float beyond = Math.Max(mins[axis] - place[axis], place[axis] - maxs[axis]);
			if (beyond > 0)
				clear += beyond * beyond;
		}
		return Math.Clamp((Math.Sqrt(clear) - CBM_DeckPilotedVehicle.NEAR_METRES) / CBM_DeckPilotedVehicle.CLEAR_METRES, 0, 1);
	}

	//! A pilot's client arms one landing report per arrival; the server applies the one it holds.
	protected void TrackLandings(IEntity owner, float timeSlice)
	{
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			IEntity body = carried.Entity;
			CBM_DeckPilotedVehicle piloted = carried.Piloted;
			if (!piloted || !body || body.IsDeleted() || !IsSimulatedHere(body))
				continue;
			if (!Replication.IsClient())
			{
				if (piloted.LandingPose && piloted.LandingDeck == this)
					ApplyLanding(owner, carried, piloted);
				continue;
			}
			RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
			if (replication && replication.IsOwner() && !carried.Simulation.HasAnyGroundContact() && !m_aSupportedIds.Contains(replication.Id()))
				piloted.AirSeconds += timeSlice;
			else
				piloted.AirSeconds = 0;
			// One report per arrival; brief skid/wheel contact loss must not rearm it.
			if (piloted.AirSeconds > 1)
			{
				piloted.LandingArmed = true;
				piloted.LandingDeck = null;
			}
		}
	}

	static void ReceiveLanding(IEntity ship, IEntity body, int player, array<float> pose, WorldTimestamp stamp)
	{
		if (Replication.IsClient() || !ship || !body || !pose || pose.Count() != 7 || PilotPlayer(body) != player)
			return;
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.Cast(ship.FindComponent(CBM_FlightDeckComponent));
		if (!deck || !deck.m_aCandidates.Contains(body) || !deck.ShipBelow(ship, body, DECK_TRACE_METRES))
			return;
		CBM_DeckPilotedVehicle piloted = FindPiloted(body, true);
		if (!piloted)
			return;
		piloted.LandingPose = pose;
		piloted.LandingTime = stamp;
		piloted.LandingDeck = deck;
	}

	//! The reported contact pose belongs to the pilot's displayed ship. Reconstruct it on this
	//! physics step's ship; keep the server's already simulated landing motion.
	protected void ApplyLanding(IEntity owner, CBM_DeckCarriedVehicle carried, CBM_DeckPilotedVehicle piloted)
	{
		ChimeraWorld clock = ChimeraWorld.CastFrom(owner.GetWorld());
		float age = clock.GetServerTimestamp().DiffMilliseconds(piloted.LandingTime);
		if (age < -1000 || age > 1000)
		{
			piloted.LandingPose = null;
			return;
		}
		IEntity body = carried.Entity;
		if (!StandsOnDeck(owner, body, carried.Simulation))
			return;
		vector ship[4], local[4], target[4];
		owner.GetPhysics().GetWorldTransform(ship);
		CBM_ShipPlaybackComponent.BlendPose(piloted.LandingPose, 0, piloted.LandingPose, 0, 0, local);
		Math3D.MatrixMultiply4(ship, local, target);
		piloted.LandingPose = null;
		// Accept a nearby contact on this deck, never an arbitrary remote placement.
		if (!(vector.DistanceSq(body.GetOrigin(), target[3]) <= DECK_TRACE_METRES * DECK_TRACE_METRES))
			return;
		if (carried.Hold && carried.Hold.Locked)
			UnlockCargo(owner, carried.Hold, "landing_frame", "");
		piloted.SetUncorrected(true);
		Physics physics = body.GetPhysics();
		vector velocity = physics.GetVelocity();
		vector turn = physics.GetAngularVelocity();
		body.SetWorldTransform(target);
		body.Update();
		physics.SetVelocity(velocity);
		physics.SetAngularVelocity(turn);
		physics.SetActive(ActiveState.ACTIVE);
		if (m_bDebugLogging)
			Print(string.Format("CBM_DECK event=pilot_landing ship=%1 vehicle=%2 local=%3 age_ms=%4", owner.GetName(), Describe(body), local[3], age), LogLevel.NORMAL);
	}

	//! Remote angular velocity is unavailable; estimate yaw only to reject network tilt noise.
	protected void TrackProxy(Physics ship, float timeSlice)
	{
		if (m_bShipSimulated)
		{
			m_bProxyKnown = false;
			m_fProxyTurnSeconds = 0;
			m_fProxyYawRate = 0;
			return;
		}

		vector pose[4];
		ship.GetDirectWorldTransform(pose);
		vector velocity = ship.GetVelocity();
		m_fProxyTurnSeconds += timeSlice;
		if (m_bProxyKnown)
		{
			// Each axis turned by an angle about the turn's axis: their cross products sum to twice its
			// sine along it.
			vector turned;
			for (int axis = 0; axis < 3; axis++)
			{
				turned = turned + Cross(m_vProxyPose[axis], pose[axis]);
			}

			float yaw = vector.Dot(turned, pose[1]) * 0.5;
			// The proxy can hold an orientation across several client steps.
			if (yaw != 0)
			{
				float yawRate = yaw / m_fProxyTurnSeconds;
				// Bound consecutive playback corrections without discarding sparse turn samples.
				float maxChange = MAX_PROXY_TURN_ACCELERATION * Math.Min(timeSlice, MAX_PROXY_TURN_STEP_SECONDS);
				m_fProxyYawRate = Math.Clamp(yawRate, m_fProxyYawRate - maxChange, m_fProxyYawRate + maxChange);
				m_fProxyTurnSeconds = 0;
			}
			else if (m_fProxyTurnSeconds > PROXY_TURN_SECONDS)
				m_fProxyYawRate *= 1 - Math.Min(1, timeSlice / PROXY_TURN_SECONDS);
			vector turn = pose[1] * m_fProxyYawRate;
			m_vProxyTurn = m_vProxyTurn + (turn - m_vProxyTurn) * Math.Min(1, timeSlice / PROXY_TURN_SECONDS);
			vector acceleration = (velocity - m_vProxyVelocity) * (1 / timeSlice);
			m_vProxyAcceleration = m_vProxyAcceleration + (acceleration - m_vProxyAcceleration) * Math.Min(1, timeSlice / PROXY_ACCELERATION_SECONDS);
		}
		else
		{
			m_vProxyTurn = vector.Zero;
			m_vProxyAcceleration = vector.Zero;
			m_fProxyTurnSeconds = 0;
			m_fProxyYawRate = 0;
		}

		for (int row = 0; row < 4; row++)
		{
			m_vProxyPose[row] = pose[row];
		}

		m_vProxyVelocity = velocity;
		m_bProxyKnown = true;
	}

	vector DeckVelocityAt(vector point)
	{
		Physics ship = GetOwner().GetPhysics();
		if (m_bShipSimulated || !m_bProxyKnown)
			return ship.GetVelocityAt(point);

		return ship.GetVelocity() + Cross(m_vProxyTurn, point - WorldCentreOfMass(ship));
	}

	vector DeckTurn()
	{
		if (m_bShipSimulated || !m_bProxyKnown)
			return GetOwner().GetPhysics().GetAngularVelocity();

		return m_vProxyTurn;
	}

	protected bool IsDeckMoving()
	{
		return GetOwner().GetPhysics().GetVelocity().LengthSq() > WAKE_SPEED * WAKE_SPEED || DeckTurn().LengthSq() > WAKE_TURN * WAKE_TURN;
	}

	protected static vector Cross(vector a, vector b)
	{
		return Vector(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
	}

	protected void CarryVehicles(IEntity owner, Physics ship, float timeSlice)
	{
		for (int index = m_aCarried.Count() - 1; index >= 0; index--)
		{
			CBM_DeckCarriedVehicle carried = m_aCarried[index];
			IEntity vehicle = carried.Entity;
			if (!vehicle || vehicle.IsDeleted() || !vehicle.GetPhysics() || !m_aCandidates.Contains(vehicle))
			{
				Release(carried, "gone");
				m_aCarried.Remove(index);
				continue;
			}

			bool simulated = IsSimulatedHere(vehicle);
			bool supported = HeldOnGear(carried) || StandsOnDeck(owner, vehicle, carried.Simulation);
			carried.PlacementGrace = Math.Max(0, carried.PlacementGrace - timeSlice);
			if (supported)
				carried.PlacementGrace = 0;
			if (s_bCarryDisabled || !simulated || (!supported && carried.PlacementGrace <= 0))
			{
				if (carried.CarriedSteps > 0)
				{
					if (simulated)
						Release(carried, "left_deck");
					else
						Release(carried, "simulated_elsewhere");
				}

				continue;
			}

			if (supported && carried.Piloted && !Replication.IsClient())
				carried.Piloted.SupportedAt = owner.GetWorld().GetWorldTime() / 1000;
			PrimeCarry(carried, timeSlice);
		}
	}

	protected void PrimeCarry(CBM_DeckCarriedVehicle carried, float timeSlice)
	{
		IEntity vehicle = carried.Entity;
		Physics physics = vehicle.GetPhysics();
		CBM_DeckPilotedVehicle piloted = carried.Piloted;
		if (piloted && Replication.IsClient() && piloted.LandingArmed && StandsOnDeck(GetOwner(), vehicle, carried.Simulation))
		{
			piloted.LandingArmed = false;
			SCR_PlayerController player = SCR_PlayerController.Cast(GetGame().GetPlayerController());
			if (player && PilotOf(vehicle) == player.GetControlledEntity())
			{
				vector ship[4], body[4], local[4];
				GetOwner().GetPhysics().GetWorldTransform(ship);
				physics.GetWorldTransform(body);
				Math3D.MatrixInvMultiply4(ship, body, local);
				array<float> pose = {};
				CBM_ShipPlaybackComponent.PackPose(local, pose);
				piloted.LandingDeck = this;
				player.CBM_ReportDeckLanding(GetOwner(), vehicle, pose);
			}
		}
		bool moving = IsDeckMoving();
		if (carried.CarriedSteps == 0)
		{
			physics.SetActive(ActiveState.ACTIVE);
			if (m_bDebugLogging)
				Print(string.Format("CBM_DECK event=carry ship=%1 vehicle=%2 local=%3 ship_speed=%4 damping=%5", GetOwner().GetName(), Describe(vehicle), GetOwner().CoordToLocal(vehicle.GetOrigin()), GetOwner().GetPhysics().GetVelocity().Length().ToString(-1, 2), carried.Damping), LogLevel.NORMAL);
		}

		// Lead the deck's velocity by its gain over the last step. Remote proxies use
		// smoothed acceleration because their velocity changes in network updates.
		vector deckVelocity = DeckVelocityAt(vehicle.CoordToParent(physics.GetCenterOfMass()));
		carried.Shift = deckVelocity;
		if (!m_bShipSimulated)
			carried.Shift = deckVelocity + m_vProxyAcceleration * (timeSlice * CARRY_LEAD);
		else if (carried.CarriedSteps > 0)
			carried.Shift = deckVelocity + (deckVelocity - carried.DeckVelocity) * CARRY_LEAD;

		carried.TurnShift = DeckTurn();
		carried.DeckVelocity = deckVelocity;
		carried.Pending = moving;
		if (carried.CarriedSteps > 0)
			carried.PlaybackPhysics += timeSlice * 1000;
		carried.CarriedSteps++;
	}

	//! Explicit placement only; normal airborne vehicles must still make contact to be carried.
	void BeginPlacement(IEntity body)
	{
		if (!m_bCarryVehicles || s_bCarryDisabled || !IsSimulatedHere(body))
			return;
		SearchCandidates(GetOwner());
		CBM_DeckCarriedVehicle carried = Find(body);
		if (!carried)
			return;
		Release(carried, "placed");
		if (carried.Hold)
			ReleaseCargo(carried.Hold, "placed");
		carried.PlacementGrace = 0.25;
		m_bShipSimulated = IsSimulatedHere(GetOwner());
		PrimeCarry(carried, 0);
	}

	protected void HoldCargo(IEntity owner, Physics ship, float timeSlice)
	{
		bool moving = IsDeckMoving();
		for (int index = m_aCargo.Count() - 1; index >= 0; index--)
		{
			CBM_DeckHeldCargo cargo = m_aCargo[index];
			IEntity body = cargo.Entity;
			if (!body || body.IsDeleted() || !body.GetPhysics())
			{
				RestoreContact(owner, cargo);
				ReleaseCargo(cargo, "gone");
				m_aCargo.Remove(index);
				continue;
			}
			if (!m_aCandidates.Contains(body))
			{
				RestoreContact(owner, cargo);
				ReleaseCargo(cargo, "gone");
				cargo.Departure += timeSlice;
				if (!cargo.WasSupported || !IsMovedByNetwork(body) || cargo.Departure >= DEPARTURE_SECONDS)
					m_aCargo.Remove(index);
				continue;
			}
			// A held body is let go of only by a break; a free one is tracked while it stands on the
			// deck.
			Physics physics = body.GetPhysics();
			bool supported = cargo.Locked || IsShown(body) || CargoStandsOnDeck(owner, cargo);
			cargo.WasSupported = cargo.WasSupported || supported;
			if (supported)
				cargo.Departure = 0;
			else
				cargo.Departure += timeSlice;
			if (!supported)
			{
				RestoreContact(owner, cargo);
				if (cargo.Steps > 0)
					ReleaseCargo(cargo, "left_deck");

				continue;
			}

			KeepContact(owner, cargo, physics);
			// Never joint a displayed server hold or a networked body to a remote ship.
			if (IsShown(body) || !IsSimulatedHere(body) || (!m_bShipSimulated && IsMovedByNetwork(body)))
			{
				if (cargo.Steps > 0)
					ReleaseCargo(cargo, "simulated_elsewhere");

				continue;
			}

			vector centre = WorldCentreOfMass(physics);
			if (cargo.Steps == 0 || moving)
				physics.SetActive(ActiveState.ACTIVE);
			if (cargo.Steps == 0)
			{
				if (m_bDebugLogging)
					Print(string.Format("CBM_DECK event=cargo ship=%1 cargo=%2 local=%3 mass=%4 ship_speed=%5", owner.GetName(), Describe(body), owner.CoordToLocal(centre), physics.GetMass().ToString(-1, 0), ship.GetVelocity().Length().ToString(-1, 2)), LogLevel.NORMAL);
			}

			cargo.Steps++;
			if (!m_bShipSimulated)
				continue;
			if (cargo.Locked)
			{
				if (s_bLockDisabled)
					UnlockCargo(owner, cargo, "lock_disabled", "");
				else
					HoldLockedCargo(owner, ship, cargo, physics, centre, timeSlice);

				continue;
			}

			if (cargo.DrivenAt >= 0 && owner.GetWorld().GetWorldTime() / 1000 - cargo.DrivenAt < DRIVER_IDLE_SECONDS)
			{
				cargo.StillSeconds = 0;
				continue;
			}

			if (s_bLockDisabled || cargo.ReleaseCooldown > 0)
			{
				cargo.ReleaseCooldown -= timeSlice;
				cargo.StillSeconds = 0;
				cargo.StillDisplacement = vector.Zero;
				continue;
			}

			// The still window integrates the body's velocity against the deck along the deck: after
			// a step the normal component reads the gravity increment the contact takes back.
			vector shipVelocity = ship.GetVelocityAt(centre);
			vector up = owner.GetTransformAxis(1);
			vector relativeVelocity = physics.GetVelocity() - shipVelocity;
			vector alongDeck = relativeVelocity - up * vector.Dot(relativeVelocity, up);
			bool tilted;
			if (LocksTilt(cargo))
			{
				vector bodyUp = AxisInShip(ship, physics, 1);
				if (cargo.StillSeconds == 0)
					cargo.StillUp = bodyUp;
				else
					tilted = Cross(bodyUp, cargo.StillUp).Length() > STILL_RADIANS;
			}

			cargo.StillSeconds += timeSlice;
			cargo.StillDisplacement = cargo.StillDisplacement + alongDeck * timeSlice;
			if (cargo.StillDisplacement.Length() > STILL_METRES || tilted)
			{
				cargo.StillSeconds = 0;
				cargo.StillDisplacement = vector.Zero;
				continue;
			}

			if (cargo.StillSeconds >= STILL_SECONDS)
				LockCargo(owner, ship, cargo, physics, centre, shipVelocity, timeSlice);
		}
	}

	protected static void AppendLocalPose(IEntity body, vector ship[4], array<vector> states)
	{
		vector world[4], local[4];
		body.GetWorldTransform(world);
		Math3D.MatrixInvMultiply4(ship, world, local);
		for (int row = 0; row < 4; row++)
			states.Insert(local[row]);
	}

	protected static void ApplyLocalPose(IEntity body, vector ship[4], array<vector> states, int offset)
	{
		vector local[4], world[4];
		for (int row = 0; row < 4; row++)
			local[row] = states[offset + row];
		Math3D.MatrixMultiply4(ship, local, world);
		body.SetWorldTransform(world);
		body.Update();
	}

	//! Rapid sliding or rocking needs the intermediate physics poses that 30 Hz omits.
	bool NeedsFastPoses()
	{
		Physics ship = GetOwner().GetPhysics();
		vector shipTurn = ship.GetAngularVelocity();
		foreach (CBM_DeckHeldCargo cargo : m_aCargo)
		{
			if (!cargo.Entity || cargo.Entity.IsDeleted())
				continue;
			Physics body = cargo.Entity.GetPhysics();
			if (!body)
				continue;
			vector velocity = body.GetVelocity() - ship.GetVelocityAt(WorldCentreOfMass(body));
			vector turn = body.GetAngularVelocity() - shipTurn;
			// 0.1 m/s sliding or 0.02 rad/s rocking relative to the deck.
			if (velocity.LengthSq() > 0.01 || turn.LengthSq() > 0.0004)
				return true;
		}
		return false;
	}

	//! Include sliding bodies so releasing a friction joint does not switch playback clocks.
	void CaptureDeckPose(vector shipTransform[4], CBM_DeckPose pose, CBM_DeckPose anchor, float tolerance)
	{
		if (!m_bCarryVehicles && !m_bHoldCargo) return;
		IEntity owner = GetOwner();
		foreach (CBM_DeckHeldCargo cargo : m_aCargo)
		{
			if (s_bDeckDisabled || !cargo.Entity || cargo.Entity.IsDeleted() || !cargo.Entity.GetPhysics())
				continue;
			bool supported = cargo.Locked || CargoStandsOnDeck(owner, cargo);
			cargo.WasSupported = cargo.WasSupported || supported;
			// A departure retains the observer's clock; passing aircraft never join it.
			if (!supported && (!cargo.WasSupported || !IsMovedByNetwork(cargo.Entity) || cargo.Departure >= DEPARTURE_SECONDS))
				continue;

			RplComponent replication = RplComponent.Cast(cargo.Entity.FindComponent(RplComponent));
			if (!replication || !replication.Id().IsValid())
				continue;

			pose.Ids.Insert(replication.Id());
			float weight = 1 - CBM_DeckPlaybackBlend.Ease(cargo.Departure);
			if (!supported)
				weight = -weight;
			pose.Weights.Insert(weight);
			vector world[4], local[4];
			cargo.Entity.GetWorldTransform(world);
			Math3D.MatrixInvMultiply4(shipTransform, world, local);
			int previous = -1;
			if (anchor)
				previous = anchor.Ids.Find(replication.Id());
			if (previous >= 0 && SameDeckPose(cargo.Entity, local, anchor, previous, tolerance))
				continue;
			pose.Updates.Insert(pose.Ids.Count() - 1);
			CBM_ShipPlaybackComponent.PackPose(local, pose.Places);
		}

		if (PublishReleased(owner, pose.Ids, shipTransform))
			Replication.BumpMe();
		m_aHeldIds = pose.Ids;
	}

	//! Bound both translation and rotation against the anchor, so small steps cannot accumulate drift.
	protected bool SameDeckPose(IEntity body, vector local[4], CBM_DeckPose anchor, int index, float tolerance)
	{
		if (tolerance <= 0)
			return false;
		vector previous[4], mins, maxs;
		CBM_ShipPlaybackComponent.BlendPose(anchor.Places, index, anchor.Places, index, 0, previous);
		body.GetBounds(mins, maxs);
		for (int corner = 0; corner < 8; corner++)
		{
			vector point;
			for (int axis = 0; axis < 3; axis++)
			{
				point[axis] = mins[axis];
				if (corner & (1 << axis))
					point[axis] = maxs[axis];
			}
			if (vector.DistanceSq(point.Multiply4(local), point.Multiply4(previous)) > tolerance * tolerance)
				return false;
		}
		return true;
	}

	void PlayDeckPose(CBM_DeckPose from, CBM_DeckPose to, float share, float seconds)
	{
		if (!m_bCarryVehicles && !m_bHoldCargo) return;
		CBM_DeckPose membership = from;
		if (share >= 1)
			membership = to;
		bool changed = m_aHeldIds.Count() != membership.Ids.Count();
		for (int index = 0; !changed && index < m_aHeldIds.Count(); index++)
			changed = m_aHeldIds[index] != membership.Ids[index];
		if (changed)
		{
			m_aHeldBodies.Clear();
			for (int index = m_PlaybackBlends.Count() - 1; index >= 0; index--)
			{
				if (!membership.Ids.Contains(m_PlaybackBlends.GetKey(index)))
					m_PlaybackBlends.RemoveElement(index);
			}
		}
		m_aHeldIds = membership.Ids;
		m_aSupportedIds.Clear();
		m_aHeldPlaces.Clear();
		m_aHeldWeights.Clear();
		m_aHeldVelocities.Clear();
		m_aHeldTurns.Clear();
		foreach (int index, RplId id : m_aHeldIds)
		{
			int first = from.Ids.Find(id);
			int last = to.Ids.Find(id);
			if (membership.Weights[index] > 0)
				m_aSupportedIds.Insert(id);
			vector placed[4];
			if (first >= 0 && last >= 0)
				CBM_ShipPlaybackComponent.BlendPose(from.Places, first, to.Places, last, share, placed);
			else
				CBM_ShipPlaybackComponent.BlendPose(membership.Places, index, membership.Places, index, 0, placed);
			for (int row = 0; row < 4; row++)
				m_aHeldPlaces.Insert(placed[row]);
			float weight = Math.AbsFloat(membership.Weights[index]);
			if (first >= 0 && last >= 0)
				weight = Math.Lerp(Math.AbsFloat(from.Weights[first]), Math.AbsFloat(to.Weights[last]), share);
			m_aHeldWeights.Insert(weight);
			vector velocity = vector.Zero;
			vector turn = vector.Zero;
			if (first >= 0 && last >= 0 && seconds > 0)
			{
				vector begin[4], end[4];
				CBM_ShipPlaybackComponent.BlendPose(from.Places, first, from.Places, first, 0, begin);
				CBM_ShipPlaybackComponent.BlendPose(to.Places, last, to.Places, last, 0, end);
				velocity = (end[3] - begin[3]) / seconds;
				for (int axis = 0; axis < 3; axis++)
					turn = turn + Cross(begin[axis], end[axis]) * (0.5 / seconds);
			}
			m_aHeldVelocities.Insert(velocity);
			m_aHeldTurns.Insert(turn);
		}
	}

	//! Save motion when a published hold ends. Networked vehicles already receive their free motion.
	protected bool PublishReleased(IEntity owner, array<RplId> held, vector shipTransform[4])
	{
		bool changed;
		for (int index = m_aReleasedIds.Count() - 1; index >= 0; index--)
		{
			RplComponent previous = RplComponent.Cast(Replication.FindItem(m_aReleasedIds[index]));
			if (previous && previous.GetEntity() && !previous.GetEntity().IsDeleted() && !held.Contains(m_aReleasedIds[index]))
				continue;

			m_aReleasedIds.RemoveOrdered(index);
			for (int row = 0; row < 6; row++)
			{
				m_aReleasedStates.RemoveOrdered(index * 6);
			}
			changed = true;
		}

		foreach (RplId id : m_aHeldIds)
		{
			if (held.Contains(id) || m_aReleasedIds.Contains(id))
				continue;

			RplComponent replication = RplComponent.Cast(Replication.FindItem(id));
			if (!replication)
				continue;

			IEntity body = replication.GetEntity();
			if (!body || body.IsDeleted() || !body.GetPhysics() || IsMovedByNetwork(body))
				continue;

			m_aReleasedIds.Insert(id);
			AppendLocalPose(body, shipTransform, m_aReleasedStates);
			m_aReleasedStates.Insert(owner.VectorToLocal(body.GetPhysics().GetVelocity()));
			m_aReleasedStates.Insert(owner.VectorToLocal(body.GetPhysics().GetAngularVelocity()));
			changed = true;
		}
		return changed;
	}

	//! Resume only after both hold removal and its release state arrive.
	protected void ReleaseStopped(IEntity owner)
	{
		if (m_aReleasedStates.Count() != m_aReleasedIds.Count() * 6)
			return;

		vector shipTransform[4];
		owner.GetWorldTransform(shipTransform);
		for (int index = m_aStopped.Count() - 1; index >= 0; index--)
		{
			IEntity body = m_aStopped[index];
			if (body && !body.IsDeleted())
			{
				RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
				if (replication && m_aHeldIds.Contains(replication.Id()))
					continue;

				if (!replication || !body.GetPhysics())
					continue;

				int released = m_aReleasedIds.Find(replication.Id());
				if (released < 0)
					continue;

				ApplyLocalPose(body, shipTransform, m_aReleasedStates, released * 6);
				Physics physics = body.GetPhysics();
				physics.ChangeSimulationState(SimulationState.SIMULATION);
				physics.SetVelocity(owner.VectorToParent(m_aReleasedStates[released * 6 + 4]));
				physics.SetAngularVelocity(owner.VectorToParent(m_aReleasedStates[released * 6 + 5]));
				physics.SetActive(ActiveState.ACTIVE);
			}

			m_aStopped.Remove(index);
		}
	}

	//! Frame updates keep controls active even when no client body needs a physics step.
	static void UpdateClientDecks(World world, bool frameEnd = false)
	{
		if (!s_aDecks || s_bDeckDisabled || !Replication.IsClient())
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && deck.GetOwner().GetWorld() == world)
			{
				deck.PlaceHeld(deck.GetOwner(), frameEnd);
				deck.ReportDriving();
			}
		}
	}

	//! Character contacts need a common moving frame. Scope parenting to physics so native
	//! actions and networking still see each vehicle as its own root.
	static void SetClientContactParents(World world, bool attach)
	{
		if (!Replication.IsClient() || !s_aDecks)
			return;
		// The native vehicle camera follows the root parent of the local player's seat.
		IEntity seat;
		ChimeraCharacter player = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (attach && player)
			seat = SCR_CompartmentAccessComponent.CBM_SeatVehicle(player.GetCompartmentAccessComponent().GetCompartment());
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (!deck || !deck.GetOwner() || deck.GetOwner().GetWorld() != world)
				continue;
			if (!attach)
			{
				deck.DetachContactChildren();
				continue;
			}
			foreach (IEntity body : deck.m_aHeldBodies)
			{
				if (!body || body.IsDeleted() || body == seat || body.GetParent() || !deck.IsShown(body))
					continue;
				Physics physics = body.GetPhysics();
				if (!physics || physics.GetSimulationState() != SimulationState.COLLISION)
					continue;
				deck.GetOwner().AddChild(body, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
				deck.m_aContactChildren.Insert(body);
			}
		}
	}

	protected void DetachContactChildren()
	{
		foreach (IEntity body : m_aContactChildren)
		{
			if (body && !body.IsDeleted() && body.GetParent() == GetOwner())
				GetOwner().RemoveChild(body, true);
		}
		m_aContactChildren.Clear();
	}

	//! Preserve a grounded owner's current motion through hull playback its physics could not cover.
	void CarryOwnerPlayback(vector previous[4], vector to[4], float advanced, bool recovering)
	{
		if (advanced <= 0)
			return;
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			float simulated = carried.PlaybackPhysics;
			carried.PlaybackPhysics = 0;
			IEntity body = carried.Entity;
			if (!recovering || s_bDeckDisabled || s_bCarryDisabled || m_bWreckReleased || !body || body.IsDeleted() || carried.CarriedSteps == 0 || !IsSimulatedHere(body) || !IsMovedByNetwork(body) || body.FindComponent(NwkMovementComponent))
				continue;
			Physics physics = body.GetPhysics();
			if (!physics || !StandsOnDeck(GetOwner(), body, carried.Simulation))
				continue;

			// Also undo excess physics advance on the first normal frame after a stall.
			array<float> poses = {};
			CBM_ShipPlaybackComponent.PackPose(previous, poses);
			CBM_ShipPlaybackComponent.PackPose(to, poses);
			vector from[4];
			CBM_ShipPlaybackComponent.BlendPose(poses, 0, poses, 1, simulated / advanced, from);
			vector pose[4], local[4];
			// Using the interpolated entity pose would discard completed motion on every correction.
			physics.GetWorldTransform(pose);
			Math3D.MatrixInvMultiply4(from, pose, local);
			Math3D.MatrixMultiply4(to, local, pose);
			vector velocity = physics.GetVelocity().InvMultiply3(from).Multiply3(to);
			vector turn = physics.GetAngularVelocity().InvMultiply3(from).Multiply3(to);
			body.SetWorldTransform(pose);
			body.Update();
			physics.SetVelocity(velocity);
			physics.SetAngularVelocity(turn);
			carried.Shift = carried.Shift.InvMultiply3(from).Multiply3(to);
			carried.TurnShift = carried.TurnShift.InvMultiply3(from).Multiply3(to);
			carried.DeckVelocity = carried.DeckVelocity.InvMultiply3(from).Multiply3(to);
		}
	}

	//! Present deck vehicles on the ship's playback clock after native prediction and placement.
	//! A landing blend starts only on the frame's last placement, from the pose the frame ends on.
	protected void PlaceHeld(IEntity owner, bool frameEnd)
	{
		float now = owner.GetWorld().GetWorldTime() / 1000;
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			IEntity vehicle = carried.Entity;
			CBM_DeckPilotedVehicle piloted = carried.Piloted;
			if (!piloted || !vehicle || vehicle.IsDeleted())
				continue;
			RplComponent replication = RplComponent.Cast(vehicle.FindComponent(RplComponent));
			if (!replication)
				continue;
			TrackFlight(owner, piloted, replication.Id(), replication.IsOwner(), now);
			int held = m_aHeldIds.Find(replication.Id());
			CBM_DeckPlaybackBlend track = m_PlaybackBlends.Get(replication.Id());
			if (piloted.Mine && track && track.Placed && held >= 0 && held < m_aHeldWeights.Count() && m_aHeldPlaces.Count() == m_aHeldIds.Count() * 4 && (piloted.Flying || m_aHeldWeights[held] < 1))
				HandOver(owner, vehicle, piloted, held, track);
		}
		if (m_bWreckReleased || (m_Flooding && m_Flooding.IsWreckSettled()))
		{
			RestartStopped();
			return;
		}
		ReleaseStopped(owner);
		int count = m_aHeldIds.Count();
		if (count == 0 || m_aHeldPlaces.Count() != count * 4)
			return;

		if (m_aHeldBodies.Count() != count)
			m_aHeldBodies.Resize(count);

		vector shipTransform[4];
		owner.GetWorldTransform(shipTransform);
		for (int index = 0; index < count; index++)
		{
			IEntity body = m_aHeldBodies[index];
			if (!body || body.IsDeleted())
			{
				RplComponent found = RplComponent.Cast(Replication.FindItem(m_aHeldIds[index]));
				if (!found || !found.GetEntity())
					continue;

				body = found.GetEntity();
				m_aHeldBodies.Set(index, body);
			}

			Physics physics = body.GetPhysics();
			if (!physics)
				continue;
			// Ground contact can flicker during lift-off. Keep the owner's presentation on
			// the deck track until its published departure blend returns to native motion.
			if (IsMovedByNetwork(body) && IsSimulatedHere(body) && !body.FindComponent(NwkMovementComponent))
				continue;

			if (!IsMovedByNetwork(body) && !m_aStopped.Contains(body))
			{
				physics.ChangeSimulationState(SimulationState.COLLISION);
				m_aStopped.Insert(body);
			}

			if (IsMovedByNetwork(body))
			{
				CBM_DeckPlaybackBlend blend = m_PlaybackBlends.Get(m_aHeldIds[index]);
				if (!blend)
				{
					blend = new CBM_DeckPlaybackBlend();
					m_PlaybackBlends.Set(m_aHeldIds[index], blend);
				}
				vector local[4], target[4];
				for (int row = 0; row < 4; row++)
					local[row] = m_aHeldPlaces[index * 4 + row];
				Math3D.MatrixMultiply4(shipTransform, local, target);
				float weight = m_aHeldWeights[index];
				CBM_DeckPilotedVehicle pilot = FindPiloted(body, false);
				// Off the deck, the pilot's own simulation continues from the last track pose.
				if (pilot && pilot.Mine && (pilot.Flying || weight < 1))
					blend.Placed = false;
				else if (pilot && pilot.LandingDeck && weight >= 1)
					blend.ApplyLanding(body, target, pilot, frameEnd);
				else
					blend.Apply(body, target, weight);
			}
			else
				ApplyLocalPose(body, shipTransform, m_aHeldPlaces, index * 4);
		}
	}

	protected bool IsShown(IEntity body)
	{
		if (!Replication.IsClient())
			return false;

		RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
		return replication && !replication.IsOwnerProxy() && m_aSupportedIds.Contains(replication.Id());
	}

	protected void RestartStopped()
	{
		DetachContactChildren();
		foreach (IEntity body : m_aStopped)
		{
			if (body && !body.IsDeleted() && body.GetPhysics())
				body.GetPhysics().ChangeSimulationState(SimulationState.SIMULATION);
		}

		m_aStopped.Clear();
		m_aHeldBodies.Clear();
	}

	void ResetDeckPlayback()
	{
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
			carried.PlaybackPhysics = 0;
		m_aHeldIds = {};
		m_aSupportedIds = {};
		m_aHeldPlaces.Clear();
		m_aHeldWeights.Clear();
		m_aHeldVelocities.Clear();
		m_aHeldTurns.Clear();
		m_PlaybackBlends.Clear();
		RestartStopped();
	}

	//! Normal response preserves cargo contact despite the ship's high momentum index.
	protected void KeepContact(IEntity owner, CBM_DeckHeldCargo cargo, Physics physics)
	{
		int response = physics.GetResponseIndex();
		if (response < SCR_EPhysicsResponseIndex.TINY_DESTRUCTIBLE || response > SCR_EPhysicsResponseIndex.HUGE_DESTRUCTIBLE)
			return;

		cargo.OwnResponse = response;
		physics.SetResponseIndex(SCR_EPhysicsResponseIndex.NORMAL);
		if (m_bDebugLogging)
			Print(string.Format("CBM_DECK event=cargo_contact ship=%1 cargo=%2 own_response=%3 local=%4", owner.GetName(), Describe(cargo.Entity), response, owner.CoordToLocal(cargo.Entity.GetOrigin())), LogLevel.NORMAL);
	}

	//! Restore only our override; preserve changes made by other systems.
	protected void RestoreContact(IEntity owner, CBM_DeckHeldCargo cargo)
	{
		int response = cargo.OwnResponse;
		if (response < 0)
			return;

		cargo.OwnResponse = -1;
		IEntity body = cargo.Entity;
		if (!body || body.IsDeleted() || !body.GetPhysics())
			return;

		Physics physics = body.GetPhysics();
		if (physics.GetResponseIndex() != SCR_EPhysicsResponseIndex.NORMAL)
			return;

		physics.SetResponseIndex(response);
		if (m_bDebugLogging)
			Print(string.Format("CBM_DECK event=cargo_contact_restored ship=%1 cargo=%2 own_response=%3 local=%4", owner.GetName(), Describe(body), response, owner.CoordToLocal(body.GetOrigin())), LogLevel.NORMAL);
	}

	//! Joint frames are centred on body mass. Break impulse = hold force * physics time slice.
	//! Cargo gets springs plus support; wheels get separate lateral and rolling holds.
	protected void LockCargo(IEntity owner, Physics ship, CBM_DeckHeldCargo cargo, Physics physics, vector centre, vector shipVelocity, float timeSlice)
	{
		IEntity body = cargo.Entity;
		cargo.StillSeconds = 0;
		cargo.StillDisplacement = vector.Zero;

		// The native frames are relative to each body's centre of mass, as the physics poses are.
		vector shipTransform[4];
		vector bodyTransform[4];
		vector anchor[4];
		ship.GetDirectWorldTransform(shipTransform);
		physics.GetDirectWorldTransform(bodyTransform);
		float weight = physics.GetMass() * GRAVITY;
		float grip = TyreGrip(owner, body);
		bool wheels = grip > 0;
		float hold = m_fCargoFriction * weight;
		float rollingHold = 0;
		vector up = shipTransform[1];
		anchor[1] = up;
		if (!wheels && hold <= 0)
		{
			// No friction holds nothing: a zero break impulse would break at once.
			if (!cargo.NoHoldWarned)
				Print(string.Format("CBM_DECK event=cargo_lock_skipped ship=%1 cargo=%2 reason=no_cargo_friction friction=%3", owner.GetName(), Describe(body), m_fCargoFriction), LogLevel.WARNING);

			cargo.NoHoldWarned = true;
			return;
		}

		if (wheels)
		{
			// The vehicle's heading along the deck, and across it.
			hold = grip * weight;
			rollingHold = m_fRollingHold * weight;
			vector forward = bodyTransform[2] - up * vector.Dot(bodyTransform[2], up);
			forward.Normalize();
			vector right = bodyTransform[0] - up * vector.Dot(bodyTransform[0], up) - forward * vector.Dot(bodyTransform[0], forward);
			right.Normalize();
			anchor[0] = right;
			anchor[2] = forward;
		}
		else
		{
			anchor[0] = shipTransform[0];
			anchor[2] = shipTransform[2];
		}

		anchor[3] = centre;
		vector shipFrame[4];
		vector bodyFrame[4];
		Math3D.MatrixInvMultiply4(shipTransform, anchor, shipFrame);
		Math3D.MatrixInvMultiply4(bodyTransform, anchor, bodyFrame);

		// Cargo is held by springs, a vehicle by a rigid joint.
		bool isCargo = !wheels && !cargo.Simulation;
		Physics6DOFJoint joint;
		Physics6DOFSpringJoint springs;
		if (isCargo)
		{
			springs = PhysicsJoint.Create6DOFSpring(owner, body, shipFrame, bodyFrame, false, hold * timeSlice);
			joint = springs;
		}
		else
		{
			joint = PhysicsJoint.Create6DOF(owner, body, shipFrame, bodyFrame, false, hold * timeSlice);
		}

		if (!joint)
		{
			Print(string.Format("CBM_DECK event=cargo_lock_failed ship=%1 cargo=%2 local=%3 joint=hold", owner.GetName(), Describe(body), owner.CoordToLocal(centre)), LogLevel.WARNING);
			return;
		}

		// A lower limit above the upper frees the axis. The up axis and the tilts about the joint's
		// right and forward axes are free, the heading locked; a wheeled body's joint leaves the
		// forward axis to the rolling joint, and another vehicle's tilt has a joint of its own.
		Physics6DOFSpringJoint rolling;
		Physics6DOFJoint tilt;
		if (wheels)
		{
			joint.SetLinearLimits(Vector(LOCKED_LIMIT, 1, 1), Vector(LOCKED_LIMIT, -1, -1));
			// No rolling hold leaves the wheels free to roll: a zero break impulse would break at once.
			if (rollingHold > 0)
			{
				rolling = PhysicsJoint.Create6DOFSpring(owner, body, shipFrame, bodyFrame, false, rollingHold * timeSlice);
				if (!rolling)
				{
					joint.Destroy();
					Print(string.Format("CBM_DECK event=cargo_lock_failed ship=%1 cargo=%2 local=%3 joint=rolling", owner.GetName(), Describe(body), owner.CoordToLocal(centre)), LogLevel.WARNING);
					return;
				}

				// Every axis is free; the spring alone acts along the wheels, from the place the joint
				// is made at.
				rolling.SetLinearLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
				rolling.SetAngularLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
				SetSpring(rolling, 2, rollingHold / ROLLING_SPRING_METRES, ROLLING_RETURN_RATE, timeSlice);
			}

			joint.SetAngularLimits(Vector(1, LOCKED_LIMIT, 1), Vector(-1, LOCKED_LIMIT, -1));
		}
		else if (isCargo)
		{
			// Every axis is free; this joint's spring acts in heading, the rows' along the deck.
			springs.SetLinearLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
			springs.SetAngularLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
			SetSpring(springs, 4, hold / SPRING_RADIANS, CARGO_RETURN_RATE, timeSlice);
			if (!LockCargoRows(owner, cargo, body, shipTransform, bodyTransform, centre, hold, timeSlice))
			{
				joint.Destroy();
				return;
			}
		}
		else
		{
			joint.SetLinearLimits(Vector(LOCKED_LIMIT, 1, LOCKED_LIMIT), Vector(LOCKED_LIMIT, -1, LOCKED_LIMIT));
			joint.SetAngularLimits(Vector(1, LOCKED_LIMIT, 1), Vector(-1, LOCKED_LIMIT, -1));
			// The joint breaks whole once any one of its axes takes its hold, so the tilt, which the
			// footprint holds, not friction, has a joint of its own at the moment that tips the body.
			tilt = PhysicsJoint.Create6DOF(owner, body, shipFrame, bodyFrame, false, TipMoment(body, weight) * timeSlice);
			if (!tilt)
			{
				joint.Destroy();
				Print(string.Format("CBM_DECK event=cargo_lock_failed ship=%1 cargo=%2 local=%3 joint=tilt", owner.GetName(), Describe(body), owner.CoordToLocal(centre)), LogLevel.WARNING);
				return;
			}

			tilt.SetLinearLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
			tilt.SetAngularLimits(Vector(LOCKED_LIMIT, 1, LOCKED_LIMIT), Vector(LOCKED_LIMIT, -1, LOCKED_LIMIT));
		}

		// Cargo stands on the deck through rigid contacts, whose friction the engine solves after the
		// joints and so cancels every pull of the springs back to its place. The ship and the body
		// stop colliding while it is held, and a second joint stands the body on the deck in their
		// stead: it holds the body's tilt and stops it going down, but lets it rise. It never breaks;
		// once the springs' break lets the body slide off its place, the deck lets go of it as well.
		Physics6DOFJoint support;
		if (isCargo)
		{
			support = PhysicsJoint.Create6DOF(owner, body, shipFrame, bodyFrame, true, -1);
			if (!support)
			{
				joint.Destroy();
				DestroyRows(cargo);
				Print(string.Format("CBM_DECK event=cargo_lock_failed ship=%1 cargo=%2 local=%3 joint=support", owner.GetName(), Describe(body), owner.CoordToLocal(centre)), LogLevel.WARNING);
				return;
			}

			// The lower limit sits a hair above the place so that the limit acts every step.
			support.SetLinearLimits(Vector(1, LOCKED_LIMIT, 1), Vector(-1, SUPPORT_RISE_METRES, -1));
			support.SetAngularLimits(Vector(LOCKED_LIMIT, 1, LOCKED_LIMIT), Vector(LOCKED_LIMIT, -1, LOCKED_LIMIT));

			// The engine keeps a pair's cached contact points while the pair no longer collides, so
			// once the joints stop the cargo colliding with the ship it leaves the collision world and
			// comes straight back, its pairs made again without them.
			physics.ChangeSimulationState(SimulationState.NONE);
			physics.ChangeSimulationState(SimulationState.SIMULATION);
			physics.SetActive(ActiveState.ACTIVE);
		}

		// Match motion only after every required joint was created.
		physics.SetVelocity(shipVelocity);
		physics.SetAngularVelocity(ship.GetAngularVelocity());
		cargo.Joint = joint;
		cargo.RollingJoint = rolling;
		cargo.SupportJoint = support;
		cargo.TiltJoint = tilt;
		cargo.TiltLocked = tilt != null;
		cargo.Locked = true;
		cargo.LockedLocal = ShipLocal(ship, centre);
		cargo.StepLocal = cargo.LockedLocal;
		cargo.LockedAxes.Clear();
		for (int axis = 0; axis < 3; axis++)
		{
			cargo.LockedAxes.Insert(Vector(vector.Dot(bodyTransform[axis], shipTransform[0]), vector.Dot(bodyTransform[axis], shipTransform[1]), vector.Dot(bodyTransform[axis], shipTransform[2])));
		}

		cargo.HoldN = hold;
		cargo.RollingHoldN = rollingHold;
		if (m_bDebugLogging)
			Print(string.Format("CBM_DECK event=cargo_lock ship=%1 cargo=%2 local=%3 ship_speed=%4 mass=%5 wheels=%6 hold_g=%7 rolling_g=%8 hold_N=%9", owner.GetName(), Describe(body), cargo.LockedLocal, ship.GetVelocity().Length().ToString(-1, 2), physics.GetMass().ToString(-1, 0), wheels, (hold / weight).ToString(-1, 3), (rollingHold / weight).ToString(-1, 3), hold.ToString(-1, 0)), LogLevel.NORMAL);
	}

	//! Roll back all rows if any joint creation fails.
	protected bool LockCargoRows(IEntity owner, CBM_DeckHeldCargo cargo, IEntity body, vector shipTransform[4], vector bodyTransform[4], vector centre, float hold, float timeSlice)
	{
		float rowHold = hold * (2.0 / CARGO_SPRING_ROWS) * (1 + Math.Cos(Math.PI / (2 * CARGO_SPRING_ROWS))) / 2;
		vector rowFrame[4];
		vector rowShipFrame[4];
		vector rowBodyFrame[4];
		rowFrame[1] = shipTransform[1];
		rowFrame[3] = centre;
		for (int row = 0; row < CARGO_SPRING_ROWS; row++)
		{
			float angle = row * Math.PI / CARGO_SPRING_ROWS;
			rowFrame[0] = shipTransform[0] * Math.Cos(angle) + shipTransform[2] * Math.Sin(angle);
			rowFrame[2] = shipTransform[2] * Math.Cos(angle) - shipTransform[0] * Math.Sin(angle);
			Math3D.MatrixInvMultiply4(shipTransform, rowFrame, rowShipFrame);
			Math3D.MatrixInvMultiply4(bodyTransform, rowFrame, rowBodyFrame);
			Physics6DOFSpringJoint spring = PhysicsJoint.Create6DOFSpring(owner, body, rowShipFrame, rowBodyFrame, false, rowHold * timeSlice);
			if (!spring)
			{
				DestroyRows(cargo);
				Print(string.Format("CBM_DECK event=cargo_lock_failed ship=%1 cargo=%2 joint=row%3", owner.GetName(), Describe(body), row), LogLevel.WARNING);
				return false;
			}

			// Every axis is free; the spring acts along the row's direction.
			spring.SetLinearLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
			spring.SetAngularLimits(Vector(1, 1, 1), Vector(-1, -1, -1));
			SetSpring(spring, 0, rowHold / CARGO_SPRING_METRES, CARGO_RETURN_RATE, timeSlice);
			cargo.SpringRows.Insert(spring);
		}

		return true;
	}

	protected static void DestroyRows(CBM_DeckHeldCargo cargo)
	{
		foreach (Physics6DOFSpringJoint spring : cargo.SpringRows)
		{
			if (spring)
				spring.Destroy();
		}

		cargo.SpringRows.Clear();
	}

	//! Native spring damping scales with timestep, solver iterations and stiffness.
	protected static void SetSpring(Physics6DOFSpringJoint joint, int axis, float stiffness, float returnRate, float timeSlice)
	{
		joint.SetSpring(axis, stiffness, returnRate * timeSlice * SOLVER_ITERATIONS / stiffness);
	}

	//! Native tyre grip: lateral friction^0.6 * surface tread friction, averaged over contacts.
	protected static float TyreGrip(IEntity owner, IEntity body)
	{
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(body.FindComponent(VehicleWheeledSimulation));
		if (!simulation)
			return 0;

		float sum;
		int count;
		for (int wheel = 0; wheel < simulation.WheelCount(); wheel++)
		{
			if (!simulation.WheelHasContact(wheel))
				continue;

			IEntity contact = simulation.WheelGetContactEntity(wheel);
			if (!contact || contact.GetRootParent() != owner)
				continue;

			GameMaterial material = simulation.WheelGetContactMaterial(wheel);
			if (!material)
				continue;

			ContactSurface surface = material.GetVehicleInfo();
			if (!surface)
				continue;

			sum += Math.Pow(simulation.WheelTyreGetLateralFrictionState(wheel), 0.6) * surface.GetFrictionTread();
			count++;
		}

		if (count == 0)
			return 0;

		return sum / count;
	}

	protected void HoldLockedCargo(IEntity owner, Physics ship, CBM_DeckHeldCargo cargo, Physics physics, vector centre, float timeSlice)
	{
		bool sleeping = !physics.IsActive() && !IsDeckMoving();
		vector shipPose[4], bodyPose[4];
		if (sleeping)
		{
			ship.GetDirectWorldTransform(shipPose);
			physics.GetDirectWorldTransform(bodyPose);
			bool unchanged = cargo.SleepingPoseChecked;
			for (int row = 0; unchanged && row < 4; row++)
				unchanged = shipPose[row] == cargo.SleepingShipPose[row] && bodyPose[row] == cargo.SleepingBodyPose[row];
			// Scripts can move sleeping bodies; identical physics poses also keep StepLocal current.
			if (unchanged)
				return;
		}
		cargo.SleepingPoseChecked = false;

		vector local = ShipLocal(ship, centre);
		cargo.StepLocal = local;
		vector offset = local - cargo.LockedLocal;
		float rise = offset[1];
		float slip = Math.Max(Math.AbsFloat(offset[0]), Math.AbsFloat(offset[2]));
		float turn = HeadingTurn(ship, physics, cargo);
		float tilt;
		if (cargo.TiltLocked)
			tilt = TiltTurn(ship, physics, cargo);

		string reason;
		// Suspension can extend while the gear still supports the vehicle.
		if (rise > RISE_METRES && (!cargo.Simulation || !StandsOnDeck(owner, cargo.Entity, cargo.Simulation)))
			reason = "rise";
		else if (slip > SLIP_METRES || turn > TURN_RADIANS || tilt > TILT_RADIANS)
			reason = "broken";

		if (reason)
		{
			string trigger = reason;
			if (reason == "broken")
			{
				array<string> exceeded = {};
				if (slip > SLIP_METRES) exceeded.Insert("horizontal");
				if (turn > TURN_RADIANS) exceeded.Insert("heading");
				if (tilt > TILT_RADIANS) exceeded.Insert("tilt");
				trigger = string.Join(",", exceeded, false);
			}
			string details = string.Format("trigger=%1 rise_m=%2 horizontal_m=%3 horizontal_limit_m=%4 heading_deg=%5 heading_limit_deg=%6 tilt_deg=%7 tilt_limit_deg=%8 tilt_locked=%9", trigger, rise.ToString(-1, 4), slip.ToString(-1, 4), SLIP_METRES.ToString(-1, 4), (turn * Math.RAD2DEG).ToString(-1, 4), (TURN_RADIANS * Math.RAD2DEG).ToString(-1, 4), (tilt * Math.RAD2DEG).ToString(-1, 4), (TILT_RADIANS * Math.RAD2DEG).ToString(-1, 4), cargo.TiltLocked);
			UnlockCargo(owner, cargo, reason, details);
			return;
		}

		if (cargo.SupportJoint && physics.IsActive())
			DampAlongDeck(ship, physics, centre, timeSlice);
		if (sleeping)
		{
			Math3D.MatrixCopy(shipPose, cargo.SleepingShipPose);
			Math3D.MatrixCopy(bodyPose, cargo.SleepingBodyPose);
			cargo.SleepingPoseChecked = true;
		}
	}

	//! Spring motors saturate under load; damp relative motion to prevent ringing.
	protected void DampAlongDeck(Physics ship, Physics physics, vector centre, float timeSlice)
	{
		vector shipTransform[4];
		ship.GetDirectWorldTransform(shipTransform);
		vector up = shipTransform[1];
		vector relative = physics.GetVelocity() - ship.GetVelocityAt(centre);
		vector along = relative - up * vector.Dot(relative, up);
		// Even tiny velocity writes reset native sleep; leave final settling to physics at rest.
		if (!IsDeckMoving() && along.LengthSq() <= WAKE_SPEED * WAKE_SPEED)
			return;
		physics.SetVelocity(physics.GetVelocity() - along * Math.Min(1, CARGO_DAMPING_RATE * timeSlice));
	}

	//! Project all axes: a tilted body can have a nearly vertical forward axis.
	protected static float HeadingTurn(Physics ship, Physics body, CBM_DeckHeldCargo cargo)
	{
		vector shipTransform[4];
		vector bodyTransform[4];
		ship.GetDirectWorldTransform(shipTransform);
		body.GetDirectWorldTransform(bodyTransform);
		float sine;
		float cosine;
		for (int axis = 0; axis < 3; axis++)
		{
			vector locked = cargo.LockedAxes[axis];
			float x = vector.Dot(bodyTransform[axis], shipTransform[0]);
			float z = vector.Dot(bodyTransform[axis], shipTransform[2]);
			sine += locked[2] * x - locked[0] * z;
			cosine += locked[0] * x + locked[2] * z;
		}

		return Math.AbsFloat(Math.Atan2(sine, cosine));
	}

	protected static float TiltTurn(Physics ship, Physics body, CBM_DeckHeldCargo cargo)
	{
		return Math.Asin(Math.Min(1, Cross(AxisInShip(ship, body, 1), cargo.LockedAxes[1]).Length()));
	}

	protected static vector AxisInShip(Physics ship, Physics body, int axis)
	{
		vector shipTransform[4];
		vector bodyTransform[4];
		ship.GetDirectWorldTransform(shipTransform);
		body.GetDirectWorldTransform(bodyTransform);
		return Vector(vector.Dot(bodyTransform[axis], shipTransform[0]), vector.Dot(bodyTransform[axis], shipTransform[1]), vector.Dot(bodyTransform[axis], shipTransform[2]));
	}

	//! Approximate tipping moment in Nm from the narrower footprint extent.
	protected static float TipMoment(IEntity body, float weight)
	{
		vector mins;
		vector maxs;
		body.GetBounds(mins, maxs);
		return weight * 0.5 * Math.Min(maxs[0] - mins[0], maxs[2] - mins[2]);
	}

	protected static bool LocksTilt(CBM_DeckHeldCargo cargo)
	{
		return cargo.Simulation && !VehicleWheeledSimulation.Cast(cargo.Simulation);
	}

	//! Native body deletion can leave live joints attached to the ship.
	protected static void DestroyCargoJoints(CBM_DeckHeldCargo cargo)
	{
		cargo.SleepingPoseChecked = false;
		if (cargo.Joint)
			cargo.Joint.Destroy();

		if (cargo.RollingJoint)
			cargo.RollingJoint.Destroy();

		if (cargo.SupportJoint)
			cargo.SupportJoint.Destroy();

		if (cargo.TiltJoint)
			cargo.TiltJoint.Destroy();

		DestroyRows(cargo);
		cargo.Joint = null;
		cargo.RollingJoint = null;
		cargo.SupportJoint = null;
		cargo.TiltJoint = null;
	}

	//! Drops the joints: the body is an ordinary rigid body again, as the step left it.
	protected void UnlockCargo(IEntity owner, CBM_DeckHeldCargo cargo, string reason, string details)
	{
		DestroyCargoJoints(cargo);
		cargo.TiltLocked = false;
		cargo.Locked = false;
		cargo.LastRelease = reason;
		cargo.LastReleaseDetails = details;
		cargo.ReleaseCooldown = RELEASE_COOLDOWN_SECONDS;
		cargo.StillSeconds = 0;
		cargo.StillDisplacement = vector.Zero;
		cargo.HoldN = 0;
		cargo.RollingHoldN = 0;
		if (m_bDebugLogging)
			Print(string.Format("CBM_DECK event=cargo_unlock ship=%1 cargo=%2 reason=%3 local=%4 ship_speed=%5 %6", owner.GetName(), Describe(cargo.Entity), reason, owner.CoordToLocal(cargo.Entity.GetOrigin()), owner.GetPhysics().GetVelocity().Length().ToString(-1, 2), details), LogLevel.NORMAL);
	}

	//! Stops tracking the body and frees its hold.
	protected void ReleaseCargo(CBM_DeckHeldCargo cargo, string reason)
	{
		IEntity body = cargo.Entity;
		bool alive = body && !body.IsDeleted() && body.GetPhysics();
		if (cargo.Locked && alive)
			UnlockCargo(GetOwner(), cargo, reason, "");
		else
			DestroyCargoJoints(cargo);

		cargo.Locked = false;
		cargo.StillSeconds = 0;
		cargo.StillDisplacement = vector.Zero;
		if (cargo.Steps == 0)
			return;

		if (alive)
		{
			body.GetPhysics().SetActive(ActiveState.ACTIVE);
			if (m_bDebugLogging)
				Print(string.Format("CBM_DECK event=cargo_release ship=%1 cargo=%2 reason=%3 steps=%4 local=%5", GetOwner().GetName(), Describe(body), reason, cargo.Steps, GetOwner().CoordToLocal(body.GetOrigin())), LogLevel.NORMAL);
		}

		cargo.Steps = 0;
	}

	//! Compensate native damping only when restoring before a real integration step.
	protected void Restore(CBM_DeckCarriedVehicle carried, float timeSlice)
	{
		if (!carried.Applied)
			return;

		carried.Applied = false;
		IEntity vehicle = carried.Entity;
		if (!vehicle || vehicle.IsDeleted())
			return;

		Physics physics = vehicle.GetPhysics();
		if (!physics)
			return;

		vector shift = carried.Shift;
		if (timeSlice > 0 && carried.Damping > 0 && carried.Damping < 1)
			shift = shift * (1 / Math.Pow(1 - carried.Damping, timeSlice));

		vector turn = carried.TurnShift;
		if (timeSlice > 0 && carried.AngularDamping > 0 && carried.AngularDamping < 1)
			turn = turn * (1 / Math.Pow(1 - carried.AngularDamping, timeSlice));

		physics.SetVelocity(physics.GetVelocity() + shift);
		physics.SetAngularVelocity(physics.GetAngularVelocity() + turn);
	}

	protected void Release(CBM_DeckCarriedVehicle carried, string reason)
	{
		carried.PlaybackPhysics = 0;
		carried.Pending = false;
		Restore(carried, 0);
		if (carried.CarriedSteps == 0)
			return;

		IEntity vehicle = carried.Entity;
		if (vehicle && !vehicle.IsDeleted() && vehicle.GetPhysics())
		{
			// A vehicle this machine no longer simulates sleeps or wakes as its owner's copy does.
			if (reason != "simulated_elsewhere")
				vehicle.GetPhysics().SetActive(ActiveState.ACTIVE);

			if (m_bDebugLogging)
				Print(string.Format("CBM_DECK event=release ship=%1 vehicle=%2 reason=%3 steps=%4 local=%5", GetOwner().GetName(), Describe(vehicle), reason, carried.CarriedSteps, GetOwner().CoordToLocal(vehicle.GetOrigin())), LogLevel.NORMAL);
		}

		carried.CarriedSteps = 0;
	}

	protected static string Describe(IEntity entity)
	{
		if (entity.GetName() != string.Empty)
			return entity.GetName();

		EntityPrefabData data = entity.GetPrefabData();
		if (data)
			return data.GetPrefabName();

		return entity.ToString();
	}

	//! Physics pose uses the centre of mass; entity pose includes render interpolation.
	protected static vector WorldCentreOfMass(Physics physics)
	{
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		return transform[3];
	}

	protected static vector ShipLocal(Physics ship, vector point)
	{
		vector transform[4];
		ship.GetDirectWorldTransform(transform);
		vector offset = point - transform[3];
		return Vector(vector.Dot(offset, transform[0]), vector.Dot(offset, transform[1]), vector.Dot(offset, transform[2])) + ship.GetCenterOfMass();
	}

	protected CBM_DeckCarriedVehicle Find(IEntity vehicle)
	{
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			if (carried.Entity == vehicle)
				return carried;
		}

		return null;
	}

	protected CBM_DeckHeldCargo FindCargo(IEntity body)
	{
		foreach (CBM_DeckHeldCargo cargo : m_aCargo)
		{
			if (cargo.Entity == body)
				return cargo;
		}

		return null;
	}

	protected void SearchCandidates(IEntity owner)
	{
		m_aCandidates.Clear();
		owner.GetWorldBounds(m_vBoundsMin, m_vBoundsMax);
		owner.GetWorld().QueryEntitiesByAABB(m_vBoundsMin, m_vBoundsMax, AddCandidate, IsDeckBody, EQueryEntitiesFlags.ALL);
		foreach (IEntity candidate : m_aCandidates)
		{
			if (Vehicle.Cast(candidate))
			{
				if (Find(candidate))
					continue;

				CBM_DeckCarriedVehicle carried = new CBM_DeckCarriedVehicle();
				carried.Entity = candidate;
				carried.Simulation = VehicleBaseSimulation.Cast(candidate.FindComponent(VehicleBaseSimulation));
				carried.Damping = PrefabDamping(candidate, "LinearDamping");
				carried.AngularDamping = PrefabDamping(candidate, "AngularDamping");
				carried.Piloted = FindPiloted(candidate, true);
				m_aCarried.Insert(carried);
				// The deck holds a vehicle it carries as well.
				carried.Hold = FindCargo(candidate);
				if (!m_bHoldCargo || carried.Hold)
					continue;

				CBM_DeckHeldCargo vehicleHold = new CBM_DeckHeldCargo();
				vehicleHold.Entity = candidate;
				vehicleHold.Simulation = carried.Simulation;
				carried.Hold = vehicleHold;
				m_aCargo.Insert(vehicleHold);
				continue;
			}

			if (FindCargo(candidate))
				continue;

			CBM_DeckHeldCargo cargo = new CBM_DeckHeldCargo();
			cargo.Entity = candidate;
			m_aCargo.Insert(cargo);
		}
	}

	//! Native physics exposes no damping getter.
	protected static float PrefabDamping(IEntity body, string attribute)
	{
		EntityPrefabData data = body.GetPrefabData();
		if (data && data.GetPrefab())
		{
			// Cargo nested in the ship's prefab names itself, not a loadable prefab; its own source still inherits the rigid body.
			IEntityComponentSource rigidBody = SCR_BaseContainerTools.FindComponentSource(data.GetPrefab().ToEntitySource(), "RigidBody");
			float damping;
			if (rigidBody && rigidBody.Get(attribute, damping))
				return damping;
		}

		Print(string.Format("CBM_DECK event=damping_unread body=%1 damping=%2: no prefab rigid body to read it from, so the deck's carry leaves its drag against the deck", Describe(body), attribute), LogLevel.WARNING);
		return 0;
	}

	protected bool AddCandidate(IEntity entity)
	{
		m_aCandidates.Insert(entity);
		return true;
	}

	protected bool IsDeckBody(IEntity entity)
	{
		if (entity == GetOwner() || entity.GetParent())
			return false;

		Physics physics = entity.GetPhysics();
		if (!physics)
			return false;

		if (Vehicle.Cast(entity))
			return m_bCarryVehicles && entity.FindComponent(VehicleBaseSimulation) != null;

		// A copy this client draws on its place has left its own simulation.
		if (IsShown(entity))
			return true;

		return m_bHoldCargo && physics.IsDynamic() && physics.GetMass() >= CARGO_MIN_MASS_KG && !ChimeraCharacter.Cast(entity);
	}

	//! Non-networked cargo simulates locally on every peer.
	protected bool IsSimulatedHere(IEntity entity)
	{
		RplComponent replication = RplComponent.Cast(entity.FindComponent(RplComponent));
		// Vehicles without native movement use their own replication and physics owner.
		if (Vehicle.Cast(entity) && !entity.FindComponent(NwkMovementComponent))
			return !replication || replication.IsOwner();
		if (!replication || !replication.IsProxy() || replication.IsOwnerProxy())
			return true;

		return !IsMovedByNetwork(entity);
	}

	protected bool IsMovedByNetwork(IEntity entity)
	{
		return Vehicle.Cast(entity) != null || entity.FindComponent(NwkMovementComponent) != null;
	}

	protected bool StandsOnDeck(IEntity owner, IEntity vehicle, VehicleBaseSimulation simulation)
	{
		if (!simulation || !simulation.HasAnyGroundContact())
			return false;

		VehicleWheeledSimulation wheeled = VehicleWheeledSimulation.Cast(simulation);
		if (wheeled)
		{
			for (int wheel = 0; wheel < wheeled.WheelCount(); wheel++)
			{
				if (!wheeled.WheelHasContact(wheel))
					continue;

				IEntity contact = wheeled.WheelGetContactEntity(wheel);
				if (contact && contact.GetRootParent() == owner)
					return true;
			}

			return false;
		}

		return ShipBelow(owner, vehicle, DECK_TRACE_METRES);
	}

	protected static bool HeldOnGear(CBM_DeckCarriedVehicle carried)
	{
		return carried.Hold != null && carried.Hold.Locked && carried.Simulation != null && carried.Simulation.HasAnyGroundContact();
	}

	protected bool CargoStandsOnDeck(IEntity owner, CBM_DeckHeldCargo cargo)
	{
		if (cargo.Simulation)
			return StandsOnDeck(owner, cargo.Entity, cargo.Simulation);

		return ShipBelow(owner, cargo.Entity, CARGO_TRACE_METRES);
	}

	protected bool ShipBelow(IEntity owner, IEntity body, float metres)
	{
		vector up = owner.GetTransformAxis(1);
		TraceParam trace = new TraceParam();
		trace.Start = body.GetOrigin() + up * 0.5;
		trace.End = body.GetOrigin() - up * metres;
		trace.Flags = TraceFlags.ENTS;
		m_TraceVehicle = body;
		owner.GetWorld().TraceMove(trace, ExcludeTracedVehicle);
		m_TraceVehicle = null;
		return trace.TraceEnt && trace.TraceEnt.GetRootParent() == owner;
	}

	protected bool ExcludeTracedVehicle(notnull IEntity entity)
	{
		return entity.GetRootParent() != m_TraceVehicle;
	}

	protected void LetGoOfAll(IEntity owner, string reason)
	{
		foreach (CBM_DeckCarriedVehicle carried : m_aCarried)
		{
			Release(carried, reason);
		}

		foreach (CBM_DeckHeldCargo cargo : m_aCargo)
		{
			RestoreContact(owner, cargo);
			ReleaseCargo(cargo, reason);
		}

		m_aCarried.Clear();
		m_aCargo.Clear();
		RestartStopped();
	}

	//! Call while the body exists: deleting it leaves its joints on the ship.
	static void LetGoOfDeleted(IEntity body)
	{
		if (!s_aDecks)
			return;

		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck)
				deck.LetGoOf(body);
		}
	}

	protected void LetGoOf(IEntity body)
	{
		for (int index = m_aCarried.Count() - 1; index >= 0; index--)
		{
			if (m_aCarried[index].Entity != body)
				continue;

			Release(m_aCarried[index], "deleted");
			m_aCarried.Remove(index);
		}

		for (int index = m_aCargo.Count() - 1; index >= 0; index--)
		{
			CBM_DeckHeldCargo cargo = m_aCargo[index];
			if (cargo.Entity != body)
				continue;

			RestoreContact(GetOwner(), cargo);
			ReleaseCargo(cargo, "deleted");
			m_aCargo.Remove(index);
		}
	}

	override void OnDelete(IEntity owner)
	{
		LetGoOfAll(owner, "deck_deleted");
		if (s_aDecks)
			s_aDecks.RemoveItem(this);

		super.OnDelete(owner);
	}
}

// Every vehicle has one, and its OnDelete runs before the body goes.
modded class SCR_EditableEntityComponent
{
	override void OnDelete(IEntity owner)
	{
		CBM_FlightDeckComponent.LetGoOfDeleted(owner);
		super.OnDelete(owner);
	}
}
