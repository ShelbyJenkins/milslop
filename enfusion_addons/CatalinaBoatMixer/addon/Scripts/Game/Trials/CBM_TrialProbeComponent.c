[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Samples one floating ship for the trials, places it for each release and manoeuvre, applies the trial's deck load and gives the helm orders. CBM_TrialsComponent drives it.")]
class CBM_TrialProbeComponentClass : ScriptComponentClass
{
}

//! Trial stage a ship is under. Sample rows carry its name.
enum CBM_EStage
{
	IDLE,
	SURVEY,
	CALM,
	SETTLE,
	HEAVE,
	ROLL,
	PITCH,
	LOAD_CENTRE,
	LOAD_EDGE,
	UNLOAD,
	SEA_SETTLE,
	SEA,
	AHEAD,
	ASTERN,
	SPIN,
	COAST,
	CRASH_STOP,
	TURN,
	ASTERN_TURN,
	WATCH
}

//! Driving manoeuvre a ship runs, in the order of CBM_EStage from AHEAD.
enum CBM_EManoeuvre
{
	AHEAD,
	ASTERN,
	SPIN,
	COAST,
	CRASH_STOP,
	TURN,
	ASTERN_TURN
}

//! A vehicle or other prefab the driving trials set down on the deck to see how it rides.
[BaseContainerProps()]
class CBM_DeckCargo
{
	[Attribute("", UIWidgets.ResourcePickerThumbnail, "Prefab set down on the deck.", "et")]
	ResourceName m_sPrefab;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space position of the prefab's origin on the ship, a little above the deck.")]
	vector m_vOffset;

	[Attribute("0", UIWidgets.EditBox, "Heading relative to the ship's, degrees.")]
	float m_fYaw;
}

//! Probe for one trial ship. Every physics step it can push the deck down with the trial load;
//! every SAMPLE_INTERVAL it writes the ship's attitude, heave and speed and the water under it.
//! The plane fitted to the water over a grid covering the waterplane gives the mean level and the
//! slopes a hull of that waterplane would feel; the report estimates the real ship's motion from them.
//!
//! Each row also tells how the hull meets the waves (SeakeepingColumns): with no lift point wet
//! the hull is flying, a stem head under the water has buried the bow, and a transom top under it
//! has let the sea over the stern. The forward keel points above water the sea is rising under
//! (BowKeelColumns) are the bow lifting off the face of a wave it rides into.
//!
//! For the driving trials it runs the ship's one manoeuvre through its CBM_HelmComponent and cuts
//! the throttle near the seabed. Deck cargo rides a manoeuvre from rest and is carried along when
//! the ship is placed; a placement at speed removes it, because a vehicle teleported onto a moving
//! deck keeps none of the deck's velocity and slides off.
class CBM_TrialProbeComponent : ScriptComponent
{
	[Attribute("", UIWidgets.EditBox, "Label in the report. Empty uses the entity name.")]
	protected string m_sVariant;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space waterplane corner with the lowest x and z. Its y is ignored. Every boat authors its own.")]
	protected vector m_vWaterplaneMin;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space waterplane corner with the highest x and z. Its y is ignored. Every boat authors its own.")]
	protected vector m_vWaterplaneMax;

	[Attribute("5", UIWidgets.EditBox, "Water sample columns across the waterplane.", params: "2 20 1")]
	protected int m_iWaterplaneColumns;

	[Attribute("11", UIWidgets.EditBox, "Water sample rows along the waterplane.", params: "2 60 1")]
	protected int m_iWaterplaneRows;

	[Attribute("0", UIWidgets.EditBox, "Model-space height of the flat keel, for the draught. Every boat authors its own.")]
	protected float m_fKeelY;

	[Attribute("0", UIWidgets.EditBox, "Model-space height of the deck amidships, for freeboard and the deck loads. Every boat authors its own, above the keel.")]
	protected float m_fDeckY;

	[Attribute("0", UIWidgets.EditBox, "Model-space x of the deck-edge load, the edge of the deck amidships.")]
	protected float m_fDeckEdgeX;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space stem head: the top of the bow on the centre line, at the deck or gunwale, for the bow's freeboard. Every boat authors its own; its config says where it was measured.")]
	protected vector m_vBowTop;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space top of the transom on the centre line, the lowest edge over which the sea comes aboard at the stern, for the transom's freeboard. Every boat authors its own; its config says where it was measured.")]
	protected vector m_vTransomTop;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space bottom of the transom on the centre line, for its depth below the water. Every boat authors its own; its config says where it was measured.")]
	protected vector m_vTransomKeel;

	[Attribute("", UIWidgets.EditBox, "Model-space points on the hull's bottom along its forward half, on the centre line, under the water at rest. A wave the boat rides into must never leave one above the water; the bow lift-off columns count them. Every boat authors its own; its config says where they were measured.")]
	protected ref array<vector> m_aBowKeel;

	[Attribute("", UIWidgets.EditBox, "Optional model-space points on the aft working or flight deck. Samples the deepest immersion independently of the stern-gate sill, which may admit water during normal boat launching. Empty writes nan.")]
	protected ref array<vector> m_aAftDeckPoints;

	[Attribute("1.3", UIWidgets.EditBox, "Depth of the centre of mass below the water the settle stage places the ship at, about its expected equilibrium.")]
	protected float m_fSettleDepth;

	[Attribute("0", UIWidgets.ComboBox, "Manoeuvre this ship runs in the driving trials. Every ship runs its own at the same time, so a driving world places one ship per manoeuvre, each in water with room for it.", enums: ParamEnumArray.FromEnum(CBM_EManoeuvre))]
	protected CBM_EManoeuvre m_eManoeuvre;

	[Attribute("1", UIWidgets.ComboBox, "Side the driving trials turn and spin to, toward the open water.", enums: { new ParamEnum("Starboard", "1"), new ParamEnum("Port", "-1") })]
	protected int m_iTurnSide;

	[Attribute("6", UIWidgets.EditBox, "Keel clearance above the seabed, in metres, below which the driving trials stop the propulsion for the rest of the manoeuvre.")]
	protected float m_fShoalClearance;

	[Attribute("", UIWidgets.Object, "Prefabs the driving trials set down on the deck.")]
	protected ref array<ref CBM_DeckCargo> m_aDeckCargo;

	[Attribute("0", UIWidgets.CheckBox, "The trials only sample this ship: they never place, load or drive it, so it shows how the ship rests where it is authored.")]
	protected bool m_bWatchOnly;

	[Attribute("0", UIWidgets.EditBox, "Seconds into the trials at which the probe destroys its ship, so the report shows how the wreck comes to rest. 0 never destroys it.")]
	protected float m_fDestroyAfterSeconds;

	[Attribute("0 0 0", UIWidgets.EditBox, "Model-space metres the trials move every outboard of the ship from where its slot puts it, so a variant can try another place for the push.")]
	protected vector m_vOutboardShift;

	//! Seconds between rows; 10 Hz resolves decays and waves of several seconds.
	static const float SAMPLE_INTERVAL = 0.1;
	//! Metres the water query starts below the lower of the ocean base and the body.
	static const float WATER_PROBE_DEPTH = 10;
	//! Span of the water gradient samples, a fraction of the shortest storm wavelengths.
	static const float GRADIENT_SPAN = 4;
	//! Seconds between deck cargo rows.
	static const float CARGO_INTERVAL = 1;
	//! Rise of the water under a forward keel point, m/s, from which the sea counts as rising against the hull.
	static const float RISING_WATER = 0.05;
	//! Water height of a forward keel point that has none sampled yet.
	static const float NO_WATER = -float.MAX;
	//! Metres the sampled water may stand beyond the centre of mass on the side the native wet flag
	//! denies before the two contradict: room for the step's own motion and the wave's.
	static const float CONTACT_MARGIN = 0.25;

	protected static ref array<CBM_TrialProbeComponent> s_aShips;

	protected BuoyancyComponent m_Buoyancy;
	protected CBM_HelmComponent m_Helm;
	protected VehicleWheeledSimulation m_Simulation;
	protected CBM_ReserveBuoyancyComponent m_Reserve;
	protected vector m_vCenterOfMass;
	protected float m_fMass;
	protected vector m_vMins;
	protected vector m_vMaxs;
	//! Waterplane grid points as model-space x and z offsets from the grid centre.
	protected ref array<vector> m_aWaterplane;
	protected vector m_vWaterplaneCentre;
	protected float m_fSumX2;
	protected float m_fSumZ2;
	//! The six points the native buoyancy lifts at, in model space.
	protected ref array<vector> m_aLiftPoints;
	protected vector m_vHomeCenter;
	protected float m_fHomeYaw;
	protected bool m_bPrepared;
	protected int m_iSlot = -1;

	protected CBM_EStage m_eStage;
	protected int m_iSea;
	protected float m_fRunSeconds;
	protected float m_fStageSeconds;
	protected float m_fSinceRow;
	protected float m_fLoadTonnes;
	protected vector m_vLoadPoint;
	protected int m_iContactsSinceRow;
	protected bool m_bShoalGuard;
	protected float m_fSinceCargoRow;
	protected ref array<IEntity> m_aCargo = {};
	protected bool m_bDestroyed;
	protected bool m_bThrottleReleased;
	//! The throttle the manoeuvre ordered. An engine the sea drowns is started again for it once the
	//! controller lets it, a second between tries, as a captain turns the key; the stop and the
	//! restart are logged.
	protected float m_fOrderedThrottle;
	protected bool m_bEngineSeenOn;
	protected float m_fEngineOffSince = -1;
	protected float m_fNextEngineStart;
	protected VehicleControllerComponent m_Controller;
	//! The simulation's third wheel, on the second driven axle; -1 when the simulation has fewer.
	protected int m_iDrivenWheel = -1;

	//! Vertical velocity of the centre of mass after the previous physics step; a placement
	//! forgets it, because a teleport is not an acceleration.
	protected float m_fLastVerticalVelocity;
	protected bool m_bHasLastVerticalVelocity;
	protected float m_fVerticalAccelerationSquares;
	protected float m_fVerticalAccelerationPeak;
	protected int m_iVerticalAccelerationSteps;

	protected bool m_bEquilibriumWindowOpen;
	protected float m_fEquilibriumDepthSum;
	protected int m_iEquilibriumSamples;
	protected float m_fEquilibriumDepth;
	protected float m_fLastDepth;
	//! Physics steps since the last row on which the native centre-of-mass wetness contradicted the
	//! sampled water, and the deepest such contradiction, m; the first one is logged as an event.
	protected int m_iContactMismatchSteps;
	protected float m_fContactMismatchDepth;
	protected bool m_bWaterContactMismatchLogged;
	//! Over the physics steps since the last row, the water plane's fewest grid readings fitted, its
	//! longest hold, s, and the steps it had no plane; -1, -1 and 0 for a boat without the plane.
	protected int m_iPlaneReadingsMin = -1;
	protected float m_fPlaneHeldMax = -1;
	protected int m_iPlaneLostSteps;
	//! Leaves flat-patch readings out of the contact check; the reader rejects those on their own.
	protected ref CBM_OceanReadingGuard m_Guard = new CBM_OceanReadingGuard();
	//! Water height last sampled under each forward keel point, for the water's rise there.
	protected ref array<float> m_aBowKeelWater;

	//------------------------------------------------------------------------------------------------
	static array<CBM_TrialProbeComponent> GetShips()
	{
		if (!s_aShips)
			s_aShips = new array<CBM_TrialProbeComponent>();

		return s_aShips;
	}

	int GetSlot() { return m_iSlot; }
	CBM_EManoeuvre GetManoeuvre() { return m_eManoeuvre; }
	CBM_EStage GetStage() { return m_eStage; }
	bool IsWatchOnly() { return m_bWatchOnly; }
	float GetEquilibriumDepth() { return m_fEquilibriumDepth; }
	float GetSettleDepth() { return m_fSettleDepth; }
	//! World x and z of the centre of mass at home, where every placement puts the ship.
	vector GetHome() { return m_vHomeCenter; }

	//------------------------------------------------------------------------------------------------
	//! Sets the helm's Lock Angle to lock degrees and forgets its learned full revs, so each
	//! -cbmLockSearch test starts as the first did.
	//! \return false for a ship without outboards
	bool PrepareLockTest(float lock)
	{
		if (!m_Helm || m_Helm.GetOutboards().IsEmpty())
			return false;

		m_Helm.SetLockAngle(lock);
		m_Helm.ForgetFullRevs();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! The ship's speed along its hull, m/s, negative astern.
	float GetSurge()
	{
		Physics physics = GetOwner().GetPhysics();
		if (!physics)
			return 0;

		return vector.Dot(physics.GetVelocity(), GetOwner().GetTransformAxis(2));
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the engine has run down to its idle revs, or is off.
	bool IsEngineIdle()
	{
		return !m_Simulation || m_Simulation.EngineGetRPM() <= m_Simulation.EngineGetRPMIdle() * 1.05;
	}

	//------------------------------------------------------------------------------------------------
	//! Moves the ship's home, where every later placement puts its centre of mass, to world x and z
	//! on the heading yaw, degrees. The height stays the authored one: each placement sets it from
	//! the water. Call after Prepare and before the first placement.
	void MoveHome(float x, float z, float yaw)
	{
		m_vHomeCenter = Vector(x, m_vHomeCenter[1], z);
		m_fHomeYaw = yaw;
	}

	//------------------------------------------------------------------------------------------------
	void AssignSlot(int slot)
	{
		m_iSlot = slot;
		if (m_sVariant.IsEmpty())
			m_sVariant = GetOwner().GetName();

		if (m_sVariant.IsEmpty())
			m_sVariant = "slot" + slot.ToString();
	}

	//------------------------------------------------------------------------------------------------
	//! Sets the helm's handling setting and adds it to the variant name, so the report gives the
	//! setting its own column. A watch-only ship keeps its own. Call after AssignSlot.
	void SetHandling(float handling)
	{
		if (m_bWatchOnly || !m_Helm)
			return;

		m_Helm.SetHandling(handling);
		m_sVariant += " handling " + m_Helm.GetHandling().ToString();
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		SetEventMask(owner, EntityEvent.SIMULATE | EntityEvent.POSTSIMULATE | EntityEvent.CONTACT);
		GetShips().Insert(this);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		if (s_aShips)
			s_aShips.RemoveItem(this);

		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	//! Captures mass, centre of mass, bounds, the waterplane grid and the home position.
	//! \return empty when ready, otherwise why the ship cannot be measured
	string Prepare()
	{
		IEntity owner = GetOwner();
		Physics physics = owner.GetPhysics();
		if (!physics)
			return "no_physics";

		if (!physics.IsDynamic())
			return "static_physics";

		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		if (!m_Buoyancy)
			return "no_buoyancy_component";

		if (m_vWaterplaneMax[0] <= m_vWaterplaneMin[0] || m_vWaterplaneMax[2] <= m_vWaterplaneMin[2])
			return "waterplane_corners_inverted";

		if (m_fDeckY <= m_fKeelY)
			return "deck_not_above_keel";

		owner.GetBounds(m_vMins, m_vMaxs);
		m_vCenterOfMass = physics.GetCenterOfMass();
		m_fMass = physics.GetMass();
		m_Helm = CBM_HelmComponent.Find(owner);
		m_Simulation = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		m_Reserve = CBM_ReserveBuoyancyComponent.Cast(owner.FindComponent(CBM_ReserveBuoyancyComponent));
		if (m_Simulation && m_Simulation.WheelCount() > 2)
			m_iDrivenWheel = 2;

		if (m_vOutboardShift != vector.Zero)
		{
			if (!m_Helm || m_Helm.GetOutboards().IsEmpty())
				return "outboard_shift_without_outboards";

			foreach (CBM_OutboardComponent outboard : m_Helm.GetOutboards())
			{
				vector local[4];
				outboard.GetOwner().GetLocalTransform(local);
				local[3] = local[3] + m_vOutboardShift;
				outboard.GetOwner().SetLocalTransform(local);
			}
		}

		BuildWaterplane();
		if (!BuildLiftPoints())
			return "no_buoyancy_source";

		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		m_vHomeCenter = transform[3];
		m_fHomeYaw = Math3D.MatrixToAngles(transform)[0];
		m_bPrepared = true;
		return string.Empty;
	}

	//------------------------------------------------------------------------------------------------
	protected void BuildWaterplane()
	{
		m_aWaterplane = {};
		m_vWaterplaneCentre = 0.5 * (m_vWaterplaneMin + m_vWaterplaneMax);
		m_fSumX2 = 0;
		m_fSumZ2 = 0;
		for (int column = 0; column < m_iWaterplaneColumns; column++)
		{
			float x = m_vWaterplaneMin[0] + (m_vWaterplaneMax[0] - m_vWaterplaneMin[0]) * column / (m_iWaterplaneColumns - 1) - m_vWaterplaneCentre[0];
			for (int row = 0; row < m_iWaterplaneRows; row++)
			{
				float z = m_vWaterplaneMin[2] + (m_vWaterplaneMax[2] - m_vWaterplaneMin[2]) * row / (m_iWaterplaneRows - 1) - m_vWaterplaneCentre[2];
				m_aWaterplane.Insert(Vector(x, 0, z));
				m_fSumX2 += x * x;
				m_fSumZ2 += z * z;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Rebuilds the six points the native buoyancy lifts at as the engine does: the bounds scaled
	//! about the model origin by BoundingBoxScale and moved by BoundingBoxOffset, then one point on
	//! each face of that box on its normal through the centre of mass, in the engine's order x, y, z.
	//! \return false when the component's authored data cannot be read
	protected bool BuildLiftPoints()
	{
		BaseContainer source = m_Buoyancy.GetComponentSource(GetOwner());
		if (!source)
			return false;

		vector boxScale;
		vector boxOffset;
		source.Get("BoundingBoxScale", boxScale);
		source.Get("BoundingBoxOffset", boxOffset);
		vector boxMin = Vector(m_vMins[0] * boxScale[0] + boxOffset[0], m_vMins[1] * boxScale[1] + boxOffset[1], m_vMins[2] * boxScale[2] + boxOffset[2]);
		vector boxMax = Vector(m_vMaxs[0] * boxScale[0] + boxOffset[0], m_vMaxs[1] * boxScale[1] + boxOffset[1], m_vMaxs[2] * boxScale[2] + boxOffset[2]);
		m_aLiftPoints = {};
		m_aLiftPoints.Insert(Vector(boxMin[0], m_vCenterOfMass[1], m_vCenterOfMass[2]));
		m_aLiftPoints.Insert(Vector(boxMax[0], m_vCenterOfMass[1], m_vCenterOfMass[2]));
		m_aLiftPoints.Insert(Vector(m_vCenterOfMass[0], boxMin[1], m_vCenterOfMass[2]));
		m_aLiftPoints.Insert(Vector(m_vCenterOfMass[0], boxMax[1], m_vCenterOfMass[2]));
		m_aLiftPoints.Insert(Vector(m_vCenterOfMass[0], m_vCenterOfMass[1], boxMin[2]));
		m_aLiftPoints.Insert(Vector(m_vCenterOfMass[0], m_vCenterOfMass[1], boxMax[2]));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Logs mass, centre of mass, bounds, the waterplane and the authored buoyancy values read
	//! back from the entity source, so a report can be traced to the data the ship really had.
	void LogConfiguration()
	{
		IEntity owner = GetOwner();
		string prefabName = "inline";
		EntityPrefabData prefab = owner.GetPrefabData();
		if (prefab && !prefab.GetPrefabName().IsEmpty())
			prefabName = prefab.GetPrefabName();

		CBM_TrialsComponent.Log(string.Format("event=ship slot=%1 variant=\"%2\" mass=%3 com=%4 mins=%5 maxs=%6 yaw=%7 prefab=%8 watch_only=%9", m_iSlot, m_sVariant, m_fMass, m_vCenterOfMass, m_vMins, m_vMaxs, m_fHomeYaw, prefabName, m_bWatchOnly));
		CBM_TrialsComponent.Log(string.Format("event=hull slot=%1 waterplane_min=%2 waterplane_max=%3 grid=%4x%5 keel_y=%6 deck_y=%7 deck_edge_x=%8", m_iSlot, m_vWaterplaneMin, m_vWaterplaneMax, m_iWaterplaneColumns, m_iWaterplaneRows, m_fKeelY, m_fDeckY, m_fDeckEdgeX));
		string bowKeel;
		if (m_aBowKeel)
			bowKeel = JoinPoints(m_aBowKeel);

		CBM_TrialsComponent.Log(string.Format("event=seakeeping_points slot=%1 bow_top=%2 transom_top=%3 transom_keel=%4 lift=%5 bow_keel=%6", m_iSlot, m_vBowTop, m_vTransomTop, m_vTransomKeel, JoinPoints(m_aLiftPoints), bowKeel));
		if (m_aAftDeckPoints && !m_aAftDeckPoints.IsEmpty())
			CBM_TrialsComponent.Log(string.Format("event=aft_deck_points slot=%1 points=%2", m_iSlot, JoinPoints(m_aAftDeckPoints)));

		BaseContainer source = m_Buoyancy.GetComponentSource(owner);
		float buoyancy;
		float depthOffset;
		float applyDistanceScale;
		vector boxScale;
		vector boxOffset;
		vector linearScale;
		vector angularScale;
		source.Get("Buoyancy", buoyancy);
		source.Get("BuoyancyDepthOffset", depthOffset);
		source.Get("BuoyancyApplyDistanceScale", applyDistanceScale);
		source.Get("BoundingBoxScale", boxScale);
		source.Get("BoundingBoxOffset", boxOffset);
		source.Get("HydrodynamicScaleLinear", linearScale);
		source.Get("HydrodynamicScaleAngular", angularScale);
		CBM_TrialsComponent.Log(string.Format("event=readback slot=%1 result=OK buoyancy=%2 depth_offset=%3 apply_distance_scale=%4 box_scale=%5 box_offset=%6 linear=%7 angular=%8", m_iSlot, buoyancy, depthOffset, applyDistanceScale, boxScale, boxOffset, linearScale, angularScale));

		float thrustForward;
		float thrustReverse;
		float thrustSteering;
		array<vector> thrustPoints = {};
		source.Get("ThurstForward", thrustForward);
		source.Get("ThurstReverse", thrustReverse);
		source.Get("ThurstSteering", thrustSteering);
		source.Get("ThrustPoints", thrustPoints);
		array<vector> outboardPoints = {};
		if (m_Helm)
		{
			foreach (CBM_OutboardComponent outboard : m_Helm.GetOutboards())
			{
				outboardPoints.Insert(outboard.GetOwner().GetLocalTransformAxis(3));
			}
		}

		CBM_TrialsComponent.Log(string.Format("event=thrust slot=%1 forward=%2 reverse=%3 steering=%4 points=%5 turn_side=%6 manoeuvre=%7 outboards=%8 outboard_shift=%9", m_iSlot, thrustForward, thrustReverse, thrustSteering, JoinPoints(thrustPoints), m_iTurnSide, typename.EnumToString(CBM_EManoeuvre, m_eManoeuvre), JoinPoints(outboardPoints), m_vOutboardShift));
		LogReserveConfiguration();
		LogHelm();
		LogWheels();
	}

	//------------------------------------------------------------------------------------------------
	protected void LogReserveConfiguration()
	{
		IEntity owner = GetOwner();
		CBM_ReserveBuoyancyComponent reserve = CBM_ReserveBuoyancyComponent.Cast(owner.FindComponent(CBM_ReserveBuoyancyComponent));
		if (!reserve)
		{
			CBM_TrialsComponent.Log(string.Format("event=reserve_activity slot=%1 present=0 active=0", m_iSlot));
			return;
		}

		BaseContainer source = reserve.GetComponentSource(owner);
		bool enabled = true;
		if (source)
			source.Get("Enabled", enabled);
		float gain;
		float damping;
		float stationCap;
		float waterMotion;
		float displacement;
		bool waterPlane;
		if (!source || !source.Get("m_fGain", gain) || !source.Get("m_fDamping", damping) || !source.Get("m_fStationCap", stationCap) || !source.Get("m_fWaterMotion", waterMotion) || !source.Get("m_fDisplacement", displacement) || !source.Get("m_bWaterPlane", waterPlane))
		{
			CBM_TrialsComponent.Log(string.Format("event=reserve slot=%1 result=UNAVAILABLE", m_iSlot));
			return;
		}

		CBM_TrialsComponent.Log(string.Format("event=reserve slot=%1 result=OK gain=%2 damping=%3 station_cap=%4 water_motion=%5 displacement=%6 water_plane=%7", m_iSlot, gain, damping, stationCap, waterMotion, displacement, waterPlane));
		CBM_TrialsComponent.Log(string.Format("event=reserve_activity slot=%1 enabled=%2 active=%3", m_iSlot, enabled, reserve.IsActive()));
	}

	//------------------------------------------------------------------------------------------------
	//! Points as x:y:z joined by semicolons, one token for the report's parser.
	protected static string JoinPoints(array<vector> points)
	{
		string joined;
		foreach (int index, vector point : points)
		{
			if (index > 0)
				joined += ";";

			joined += string.Format("%1:%2:%3", point[0], point[1], point[2]);
		}

		return joined;
	}

	//------------------------------------------------------------------------------------------------
	//! Logs the player-helm toggle, the handling setting, the captain's get-in action and the gears.
	protected void LogHelm()
	{
		string actionClass = "none";
		string actionName = "none";
		CarControllerComponent controller = CarControllerComponent.Cast(GetOwner().FindComponent(CarControllerComponent));
		if (controller && controller.GetPilotCompartmentSlot())
		{
			BaseUserAction action = controller.GetPilotCompartmentSlot().GetGetInAction();
			if (action)
			{
				actionClass = action.ClassName();
				UIInfo info = action.GetUIInfo();
				if (info)
					actionName = info.GetName();
			}
		}

		bool playerHelm;
		float handling;
		if (m_Helm)
		{
			playerHelm = m_Helm.IsPlayerHelmEnabled();
			handling = m_Helm.GetHandling();
		}

		int gears = -1;
		int forwardGears = -1;
		bool simulationValid;
		if (m_Simulation)
		{
			gears = m_Simulation.GearboxGearsCount();
			forwardGears = m_Simulation.GearboxForwardGearsCount();
			simulationValid = m_Simulation.IsValid();
		}

		CBM_TrialsComponent.Log(string.Format("event=helm slot=%1 helm=%2 player_helm=%3 get_in_class=%4 get_in_name=%5 gears=%6 forward_gears=%7 simulation_valid=%8 handling=%9", m_iSlot, m_Helm != null, playerHelm, actionClass, actionName, gears, forwardGears, simulationValid, handling));
	}

	//------------------------------------------------------------------------------------------------
	//! Logs each phantom wheel's name, model-space position and radius, where its pivot put it.
	protected void LogWheels()
	{
		if (!m_Simulation)
			return;

		for (int wheel = 0; wheel < m_Simulation.WheelCount(); wheel++)
		{
			CBM_TrialsComponent.Log(string.Format("event=wheel slot=%1 index=%2 name=%3 position=%4 radius=%5", m_iSlot, wheel, m_Simulation.WheelGetName(wheel), m_Simulation.WheelGetPosition(wheel), m_Simulation.WheelGetRadius(wheel)));
		}
	}

	//------------------------------------------------------------------------------------------------
	void LogSurvey()
	{
		BaseWorld world = GetOwner().GetWorld();
		float water;
		bool hasWater = SampleWaterHeight(world, m_vHomeCenter[0], m_vHomeCenter[1], m_vHomeCenter[2], water);
		float terrain = world.GetSurfaceY(m_vHomeCenter[0], m_vHomeCenter[2]);
		CBM_TrialsComponent.Log(string.Format("event=survey slot=%1 ocean=%2 base=%3 water=%4 has_water=%5 terrain=%6 x=%7 z=%8", m_iSlot, world.IsOcean(), world.GetOceanBaseHeight(), water, hasWater, terrain, m_vHomeCenter[0], m_vHomeCenter[2]));
	}

	//------------------------------------------------------------------------------------------------
	//! Sea index written into every row: 0 the calmed sea, 1 the sea as authored, then each storm.
	void SetStage(CBM_EStage stage, int sea)
	{
		m_eStage = stage;
		m_iSea = sea;
		m_fStageSeconds = 0;
		m_fSinceRow = SAMPLE_INTERVAL;
		m_iContactMismatchSteps = 0;
		m_fContactMismatchDepth = 0;
		m_iPlaneReadingsMin = -1;
		m_fPlaneHeldMax = -1;
		m_iPlaneLostSteps = 0;
		m_bEngineSeenOn = false;
		m_fEngineOffSince = -1;
		m_fNextEngineStart = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! A downward point load on the deck amidships, on the centre line or at the deck edge.
	void SetLoad(float tonnes, bool atEdge)
	{
		if (m_bWatchOnly)
			return;

		m_fLoadTonnes = tonnes;
		float x = 0;
		if (atEdge)
			x = m_fDeckEdgeX;

		m_vLoadPoint = Vector(x, m_fDeckY, 0);
	}

	//------------------------------------------------------------------------------------------------
	void OpenEquilibriumWindow()
	{
		m_bEquilibriumWindowOpen = true;
		m_fEquilibriumDepthSum = 0;
		m_iEquilibriumSamples = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Closes the settle window and keeps its mean centre-of-mass depth below the water.
	void CloseEquilibriumWindow()
	{
		m_bEquilibriumWindowOpen = false;
		if (m_iEquilibriumSamples > 0)
			m_fEquilibriumDepth = m_fEquilibriumDepthSum / m_iEquilibriumSamples;
		else
			m_fEquilibriumDepth = m_fLastDepth;

		CBM_TrialsComponent.Log(string.Format("event=equilibrium slot=%1 com_depth=%2 samples=%3", m_iSlot, m_fEquilibriumDepth, m_iEquilibriumSamples));
	}

	//------------------------------------------------------------------------------------------------
	//! Teleports the ship so its centre of mass sits depthBelowWater under the water at its home
	//! x, z and heading, rolled about model Z and pitched about model X, with zero velocity.
	//! Call from a frame callback, never from inside a physics step.
	void PlaceRelativeToWater(float depthBelowWater, float rollDegrees, float pitchDegrees)
	{
		Place(depthBelowWater, rollDegrees, pitchDegrees, false, 0);
	}

	//------------------------------------------------------------------------------------------------
	//! Places the ship level at home at its settle depth and at rest, end for end when reversed, to
	//! settle in the sea it then floats in.
	void PlaceToSettle(bool reversed)
	{
		Place(m_fSettleDepth, 0, 0, reversed, 0);
	}

	//------------------------------------------------------------------------------------------------
	//! Starts a manoeuvre where the ship floats: speed along its own heading, its heave and turning
	//! kept, so a ship that settled in the sea meets the water it settled in.
	void StartInPlace(float speed)
	{
		Physics physics = GetOwner().GetPhysics();
		if (!m_bPrepared || !physics || m_bWatchOnly)
			return;

		vector transform[4];
		GetOwner().GetTransform(transform);
		vector heading = transform[2];
		heading[1] = 0;
		heading.Normalize();
		vector velocity = physics.GetVelocity();
		physics.SetVelocity(heading * speed + Vector(0, velocity[1], 0));
		physics.SetActive(ActiveState.ACTIVE);
		m_bShoalGuard = false;
	}

	//------------------------------------------------------------------------------------------------
	//! Places the ship level at its equilibrium depth at home, moving ahead at speed. reversed
	//! turns it end for end, so a ship going astern backs along the lane a ship going ahead drives.
	void PlaceForManoeuvre(float speed, bool reversed)
	{
		if (speed > 0)
			RemoveCargo();

		Place(m_fEquilibriumDepth, 0, 0, reversed, speed);
		m_bShoalGuard = false;
	}

	//------------------------------------------------------------------------------------------------
	protected void RemoveCargo()
	{
		foreach (int index, IEntity cargo : m_aCargo)
		{
			if (!cargo)
				continue;

			SCR_EntityHelper.DeleteEntityAndChildren(cargo);
			CBM_TrialsComponent.Log(string.Format("event=cargo_removed slot=%1 index=%2", m_iSlot, index));
		}

		m_aCargo.Clear();
	}

	//------------------------------------------------------------------------------------------------
	protected void Place(float depthBelowWater, float rollDegrees, float pitchDegrees, bool reversed, float speed)
	{
		IEntity owner = GetOwner();
		Physics physics = owner.GetPhysics();
		if (!m_bPrepared || !physics || m_bWatchOnly)
			return;

		float water;
		if (!SampleWaterHeight(owner.GetWorld(), m_vHomeCenter[0], m_vHomeCenter[1], m_vHomeCenter[2], water))
			water = m_vHomeCenter[1];

		float yaw = m_fHomeYaw;
		if (reversed)
			yaw += 180;

		vector rotation[3];
		Math3D.AnglesToMatrix(Vector(yaw, pitchDegrees, rollDegrees), rotation);

		vector center = Vector(m_vHomeCenter[0], water - depthBelowWater, m_vHomeCenter[2]);
		vector target[4];
		target[0] = rotation[0];
		target[1] = rotation[1];
		target[2] = rotation[2];
		target[3] = center - (rotation[0] * m_vCenterOfMass[0] + rotation[1] * m_vCenterOfMass[1] + rotation[2] * m_vCenterOfMass[2]);

		vector velocity = rotation[2] * speed;
		vector previous[4];
		owner.GetTransform(previous);
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		owner.SetTransform(target);
		physics.SetVelocity(velocity);
		physics.SetAngularVelocity(vector.Zero);
		physics.SetActive(ActiveState.ACTIVE);
		m_bHasLastVerticalVelocity = false;
		// A teleport is not the water rising either.
		m_aBowKeelWater = null;
		CarryCargo(previous, target, velocity);
	}

	//------------------------------------------------------------------------------------------------
	//! Moves the deck cargo from its pose on the ship at from to the same pose at to, with velocity.
	protected void CarryCargo(vector from[4], vector to[4], vector velocity)
	{
		foreach (IEntity cargo : m_aCargo)
		{
			if (!cargo)
				continue;

			vector world[4];
			cargo.GetTransform(world);
			vector local[4];
			ToShipFrame(from, world, local);
			vector moved[4];
			Math3D.MatrixMultiply4(to, local, moved);
			Physics physics = cargo.GetPhysics();
			if (physics)
			{
				physics.SetVelocity(vector.Zero);
				physics.SetAngularVelocity(vector.Zero);
			}

			cargo.SetTransform(moved);
			if (physics)
			{
				physics.SetVelocity(velocity);
				physics.SetActive(ActiveState.ACTIVE);
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A world transform in a ship's frame: its axes and position as components along the ship's.
	static void ToShipFrame(vector ship[4], vector world[4], out vector local[4])
	{
		for (int axis = 0; axis < 3; axis++)
		{
			local[axis] = Vector(vector.Dot(world[axis], ship[0]), vector.Dot(world[axis], ship[1]), vector.Dot(world[axis], ship[2]));
		}

		vector offset = world[3] - ship[3];
		local[3] = Vector(vector.Dot(offset, ship[0]), vector.Dot(offset, ship[1]), vector.Dot(offset, ship[2]));
	}

	//------------------------------------------------------------------------------------------------
	//! Sets the authored cargo down on the deck of the ship where it lies now.
	void SpawnCargo()
	{
		if (!m_aDeckCargo || m_bWatchOnly)
			return;

		IEntity owner = GetOwner();
		vector ship[4];
		owner.GetTransform(ship);
		foreach (int index, CBM_DeckCargo cargo : m_aDeckCargo)
		{
			Resource resource = Resource.Load(cargo.m_sPrefab);
			if (!resource || !resource.IsValid())
			{
				CBM_TrialsComponent.Log(string.Format("event=cargo slot=%1 index=%2 result=MISSING prefab=%3", m_iSlot, index, cargo.m_sPrefab));
				continue;
			}

			vector local[4];
			Math3D.AnglesToMatrix(Vector(cargo.m_fYaw, 0, 0), local);
			local[3] = cargo.m_vOffset;
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			Math3D.MatrixMultiply4(ship, local, params.Transform);
			IEntity spawned = GetGame().SpawnEntityPrefab(resource, owner.GetWorld(), params);
			m_aCargo.Insert(spawned);
			// Vanilla vehicle spawners set the handbrake; a vehicle without it rolls on a moving deck.
			CarControllerComponent car;
			if (spawned)
				car = CarControllerComponent.Cast(spawned.FindComponent(CarControllerComponent));

			if (car)
				car.SetPersistentHandBrake(true);

			float mass;
			if (spawned && spawned.GetPhysics())
				mass = spawned.GetPhysics().GetMass();

			CBM_TrialsComponent.Log(string.Format("event=cargo slot=%1 index=%2 result=%3 prefab=%4 mass=%5 offset=%6 handbrake=%7", m_iSlot, index, spawned != null, cargo.m_sPrefab, mass, cargo.m_vOffset, car != null));
		}
	}

	//------------------------------------------------------------------------------------------------
	void ReleaseHelm()
	{
		if (m_Helm)
		{
			m_Helm.ReleaseHelm();
			m_Helm.EndOriginalThrottle();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Gives the helm its orders: throttle from -1 full astern to 1 full ahead, and the rudder
	//! from 0 to 1 toward the ship's turn side.
	void Order(float throttle, float rudderTowardTurnSide)
	{
		if (!m_Helm || m_bWatchOnly)
			return;

		m_fOrderedThrottle = throttle;
		m_Helm.StartEngine();
		m_Helm.SetThrottle(throttle);
		m_Helm.SetRudder(rudderTowardTurnSide * m_iTurnSide);
	}

	//------------------------------------------------------------------------------------------------
	//! Keeps the ordered power on. The sea can drown the engine, the stern under for longer than the
	//! intake's grace; the controller clears the drowned flag once the intake has been dry for its
	//! dry grace, and from then on the engine is started again every second until it runs, as a
	//! captain turns the key, and the ordered throttle is given again. The stop and the restart are
	//! logged. Once the shoal guard has cut the power nothing gives it back.
	protected void DriveEngine()
	{
		if (m_bWatchOnly || m_bDestroyed || m_bThrottleReleased || m_bShoalGuard || !m_Helm || !m_Simulation || m_fOrderedThrottle == 0)
			return;

		if (m_Simulation.EngineIsOn())
		{
			if (m_fEngineOffSince >= 0)
				CBM_TrialsComponent.Log(string.Format("event=engine_restart slot=%1 stage=%2 t=%3 off_s=%4", m_iSlot, typename.EnumToString(CBM_EStage, m_eStage), m_fStageSeconds, m_fStageSeconds - m_fEngineOffSince));
			m_bEngineSeenOn = true;
			m_fEngineOffSince = -1;
			return;
		}

		if (m_bEngineSeenOn && m_fEngineOffSince < 0)
		{
			if (!m_Controller)
				m_Controller = VehicleControllerComponent.Cast(GetOwner().FindComponent(VehicleControllerComponent));
			bool drowned;
			if (m_Controller)
				drowned = m_Controller.GetEngineDrowned();
			m_fEngineOffSince = m_fStageSeconds;
			m_fNextEngineStart = m_fStageSeconds + 1;
			CBM_TrialsComponent.Log(string.Format("event=engine_stop slot=%1 stage=%2 t=%3 drowned=%4 rpm=%5", m_iSlot, typename.EnumToString(CBM_EStage, m_eStage), m_fStageSeconds, drowned.ToString(true), m_Simulation.EngineGetRPM()));
			return;
		}

		if (m_fStageSeconds < m_fNextEngineStart)
			return;

		m_fNextEngineStart = m_fStageSeconds + 1;
		if (m_Helm.StartEngine())
			m_Helm.SetThrottle(m_fOrderedThrottle);
	}

	//------------------------------------------------------------------------------------------------
	//! Hands the ship back to its native controller with the throttle closed and the gear it runs in
	//! kept, as a captain lets go of the throttle under way, and goes on sampling. Releasing the
	//! helm puts it in neutral, so the gear is set again after. Once per manoeuvre.
	void ReleaseThrottle()
	{
		if (m_bThrottleReleased || !m_Helm || !m_Simulation || m_bWatchOnly)
			return;

		m_bThrottleReleased = true;
		// This measurement preserves native coasting in gear, using the original controls.
		m_Helm.BeginOriginalThrottle();
		int gear = m_Simulation.GetGear();
		m_Helm.ReleaseHelm();
		m_Simulation.SetThrottle(0);
		m_Simulation.SetGear(gear);
		CBM_TrialsComponent.Log(string.Format("event=release slot=%1 stage_s=%2 gear=%3 rpm=%4 clutch=%5", m_iSlot, m_fStageSeconds, gear, m_Simulation.EngineGetRPM(), m_Simulation.GetClutch()));
	}

	//------------------------------------------------------------------------------------------------
	//! Zeroes the orders and stops sampling, so a manoeuvre's rows end at its length as longer ones run.
	void EndManoeuvre()
	{
		Order(0, 0);
		if (m_Helm) m_Helm.EndOriginalThrottle();
		SetStage(CBM_EStage.IDLE, m_iSea);
		CBM_TrialsComponent.Log(string.Format("event=manoeuvre_end slot=%1", m_iSlot));
	}

	//------------------------------------------------------------------------------------------------
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (other)
			m_iContactsSinceRow++;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (timeSlice <= 0 || !m_bPrepared)
			return;

		Physics physics = owner.GetPhysics();
		if (!physics)
			return;

		if (m_fLoadTonnes <= 0)
			return;

		vector transform[4];
		owner.GetTransform(transform);
		vector gravity = PhysicsWorld.GetGravity(owner);
		float impulse = m_fLoadTonnes * 1000 * -gravity[1] * timeSlice;
		physics.ApplyImpulseAt(transform[3] + transform[0] * m_vLoadPoint[0] + transform[1] * m_vLoadPoint[1] + transform[2] * m_vLoadPoint[2], Vector(0, -impulse, 0));
	}

	//------------------------------------------------------------------------------------------------
	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		if (m_eStage == CBM_EStage.IDLE || timeSlice <= 0 || !m_bPrepared)
		{
			m_bHasLastVerticalVelocity = false;
			return;
		}

		m_fRunSeconds += timeSlice;
		m_fStageSeconds += timeSlice;
		m_fSinceRow += timeSlice;
		if (!m_bDestroyed && m_fDestroyAfterSeconds > 0 && m_fRunSeconds >= m_fDestroyAfterSeconds)
		{
			m_bDestroyed = true;
			GetGame().GetCallqueue().CallLater(DestroyShip);
		}

		Physics physics = owner.GetPhysics();
		if (!physics)
			return;

		DriveEngine();

		// Vertical acceleration of the centre of mass over the step with gravity removed: what an
		// accelerometer on it reads less 1 g, zero for a hull at rest and -g for one falling freely.
		float verticalVelocity = physics.GetVelocity()[1];
		if (m_bHasLastVerticalVelocity)
		{
			float verticalAcceleration = (verticalVelocity - m_fLastVerticalVelocity) / timeSlice;
			m_fVerticalAccelerationSquares += verticalAcceleration * verticalAcceleration;
			m_fVerticalAccelerationPeak = Math.Max(m_fVerticalAccelerationPeak, Math.AbsFloat(verticalAcceleration));
			m_iVerticalAccelerationSteps++;
			CheckWaterContact(owner.GetWorld(), physics, timeSlice);
			RecordPlane();
		}

		m_fLastVerticalVelocity = verticalVelocity;
		m_bHasLastVerticalVelocity = true;
		if (m_fSinceRow < SAMPLE_INTERVAL - 0.5 * timeSlice)
			return;

		m_fSinceRow = 0;
		BaseWorld world = owner.GetWorld();
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector center = transform[3];

		float water;
		SampleWaterHeight(world, center[0], center[1], center[2], water);
		float depth = water - center[1];
		if (m_bEquilibriumWindowOpen)
		{
			m_fEquilibriumDepthSum += depth;
			m_iEquilibriumSamples++;
		}

		m_fLastDepth = depth;

		// Signs follow PlaceRelativeToWater: a positive roll lowers the model X axis and a positive
		// pitch raises the model Z axis. Roll spans the full circle: a capsized hull reads near 180.
		float roll = Math.Atan2(-transform[0][1], transform[1][1]) * Math.RAD2DEG;
		float pitch = Math.Asin(Math.Clamp(transform[2][1], -1, 1)) * Math.RAD2DEG;
		float yaw = Math3D.MatrixToAngles(transform)[0];

		float waterplaneMean;
		float waveRoll;
		float wavePitch;
		FitWaterplane(world, center, yaw, waterplaneMean, waveRoll, wavePitch);

		// Water gradient along world x and z at the centre of mass, over GRADIENT_SPAN; its
		// principal axis over a block is the direction the waves travel along.
		float east;
		float west;
		float north;
		float south;
		SampleWaterHeight(world, center[0] + 0.5 * GRADIENT_SPAN, center[1], center[2], east);
		SampleWaterHeight(world, center[0] - 0.5 * GRADIENT_SPAN, center[1], center[2], west);
		SampleWaterHeight(world, center[0], center[1], center[2] + 0.5 * GRADIENT_SPAN, north);
		SampleWaterHeight(world, center[0], center[1], center[2] - 0.5 * GRADIENT_SPAN, south);
		float gradientX = (east - west) / GRADIENT_SPAN;
		float gradientZ = (north - south) / GRADIENT_SPAN;

		vector angular = physics.GetAngularVelocity();
		vector velocity = physics.GetVelocity();
		float rollRate = -vector.Dot(angular, transform[2]) * Math.RAD2DEG;
		float pitchRate = -vector.Dot(angular, transform[0]) * Math.RAD2DEG;
		float keelDepth = water - (center[1] + (m_fKeelY - m_vCenterOfMass[1]) * transform[1][1]);
		float clearance = SeabedClearance(world, transform, water - keelDepth);
		UpdateShoalGuard(clearance);
		float freeboard = center[1] + (m_fDeckY - m_vCenterOfMass[1]) * transform[1][1] - water;

		string row = m_fRunSeconds.ToString(-1, 3) + "," + typename.EnumToString(CBM_EStage, m_eStage) + "," + m_fStageSeconds.ToString(-1, 3) + "," + m_iSlot.ToString() + "," + m_iSea.ToString();
		row += "," + center[0].ToString(-1, 3) + "," + center[1].ToString(-1, 4) + "," + center[2].ToString(-1, 3);
		row += "," + yaw.ToString(-1, 4) + "," + roll.ToString(-1, 4) + "," + pitch.ToString(-1, 4);
		row += "," + velocity[1].ToString(-1, 4) + "," + rollRate.ToString(-1, 4) + "," + pitchRate.ToString(-1, 4);
		row += "," + water.ToString(-1, 4) + "," + depth.ToString(-1, 4) + "," + keelDepth.ToString(-1, 4) + "," + freeboard.ToString(-1, 4);
		row += "," + waterplaneMean.ToString(-1, 4) + "," + waveRoll.ToString(-1, 4) + "," + wavePitch.ToString(-1, 4);
		row += "," + m_fLoadTonnes.ToString(-1, 3) + "," + transform[1][1].ToString(-1, 4);
		row += "," + gradientX.ToString(-1, 5) + "," + gradientZ.ToString(-1, 5) + "," + m_iContactsSinceRow.ToString();
		row += "," + HelmColumns(velocity, transform) + "," + clearance.ToString(-1, 2);
		row += "," + SeakeepingColumns(world, transform);
		row += "," + DrivetrainColumns();
		row += "," + ReserveLiftColumn();
		row += "," + BowKeelColumns(world, transform);
		row += "," + DrawnWaterColumns(world, transform);
		row += "," + m_iContactMismatchSteps.ToString() + "," + m_fContactMismatchDepth.ToString(-1, 3);
		row += "," + m_iPlaneReadingsMin.ToString() + "," + m_fPlaneHeldMax.ToString(-1, 2) + "," + m_iPlaneLostSteps.ToString();
		row += "," + AftDeckColumn(world, transform);
		m_iContactsSinceRow = 0;
		m_iContactMismatchSteps = 0;
		m_fContactMismatchDepth = 0;
		m_iPlaneReadingsMin = -1;
		m_fPlaneHeldMax = -1;
		m_iPlaneLostSteps = 0;
		CBM_TrialsComponent.WriteSample(row);

		m_fSinceCargoRow += SAMPLE_INTERVAL;
		if (m_fSinceCargoRow >= CARGO_INTERVAL - 0.5 * SAMPLE_INTERVAL)
		{
			m_fSinceCargoRow = 0;
			WriteCargoRows(transform, physics);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Native centre-of-mass wetness against the water sampled at the centre of mass, every physics
	//! step of a measurement, after placement and ocean build-up settle and never on the step after
	//! a teleport. The installed engine's ocean sampler can answer the native buoyancy and a script
	//! differently for a step or two, which a check over three 10 Hz rows never caught: every
	//! contradiction is counted into the row and the first is logged as an event. The native flag
	//! is a step old, and a boat at 20 m/s moves a third of a metre a step, so on a steep face the
	//! water under it can change by that much between the two readings: the margin grows by the
	//! step's travel.
	protected void CheckWaterContact(BaseWorld world, Physics physics, float timeSlice)
	{
		if (m_bWatchOnly || m_bDestroyed || !m_Buoyancy)
			return;
		if (m_eStage == CBM_EStage.CALM || m_eStage == CBM_EStage.SETTLE || m_eStage == CBM_EStage.SEA_SETTLE)
			return;

		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector center = transform[3];
		float water;
		if (!SampleWaterHeight(world, center[0], center[1], center[2], water) || m_Guard.Suspect(world, water))
			return;

		float depth = water - center[1];
		float margin = CONTACT_MARGIN + physics.GetVelocity().Length() * timeSlice;
		bool wet = m_Buoyancy.IsCenterOfMassInWater();
		if (!((wet && depth < -margin) || (!wet && depth > margin)))
			return;

		m_iContactMismatchSteps++;
		m_fContactMismatchDepth = Math.Max(m_fContactMismatchDepth, Math.AbsFloat(depth));
		if (m_bWaterContactMismatchLogged)
			return;

		m_bWaterContactMismatchLogged = true;
		CBM_TrialsComponent.Log(string.Format("event=water_contact_mismatch slot=%1 stage=%2 t=%3 depth=%4 native_com_wet=%5", m_iSlot, typename.EnumToString(CBM_EStage, m_eStage), m_fStageSeconds, depth, wet.ToString(true)));
	}

	//------------------------------------------------------------------------------------------------
	//! The water plane's last step, gathered into the next row: how many grid readings it could fit,
	//! how long it had carried on from its last fit, and whether it had no plane at all.
	protected void RecordPlane()
	{
		if (!m_Reserve)
			return;

		CBM_WaterMotion motion = m_Reserve.GetWaterMotion();
		if (!motion || !motion.IsPlane() || motion.GetPlaneSamples() == 0)
			return;

		int readings = motion.GetPlaneReadings();
		if (m_iPlaneReadingsMin < 0 || readings < m_iPlaneReadingsMin)
			m_iPlaneReadingsMin = readings;

		float held = motion.GetPlaneHeldSeconds();
		if (held < 0)
			m_iPlaneLostSteps++;
		else
			m_fPlaneHeldMax = Math.Max(m_fPlaneHeldMax, held);
	}

	//------------------------------------------------------------------------------------------------
	//! Destroys the ship outside the physics step by emptying its default hit zone. Kill would
	//! apply the hull's maximum health as damage, which its damage reduction leaves short.
	protected void DestroyShip()
	{
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(GetOwner().FindComponent(SCR_DamageManagerComponent));
		if (damage && damage.GetDefaultHitZone())
			damage.GetDefaultHitZone().SetHealth(0);

		string state = "none";
		if (damage)
			state = typename.EnumToString(EDamageState, damage.GetState());

		CBM_TrialsComponent.Log(string.Format("event=destroyed slot=%1 run_s=%2 state=%3", m_iSlot, m_fRunSeconds, state));
	}

	//------------------------------------------------------------------------------------------------
	//! Ground speed, its parts ahead and to starboard, the helm orders and the simulation's response.
	protected string HelmColumns(vector velocity, vector transform[4])
	{
		float speed = Vector(velocity[0], 0, velocity[2]).Length();
		float surge = vector.Dot(velocity, transform[2]);
		float sway = vector.Dot(velocity, transform[0]);
		float throttle;
		float rudder;
		if (m_Helm)
		{
			throttle = m_Helm.GetThrottle();
			rudder = m_Helm.GetRudder();
		}

		float simulationThrottle;
		float simulationSteering;
		int gear;
		float rpm;
		bool engine;
		if (m_Simulation)
		{
			simulationThrottle = m_Simulation.GetThrottle();
			simulationSteering = m_Simulation.GetSteering();
			gear = m_Simulation.GetGear();
			rpm = m_Simulation.EngineGetRPM();
			engine = m_Simulation.EngineIsOn();
		}

		string columns = speed.ToString(-1, 3) + "," + surge.ToString(-1, 3) + "," + sway.ToString(-1, 3);
		columns += "," + throttle.ToString(-1, 2) + "," + rudder.ToString(-1, 2) + "," + simulationThrottle.ToString(-1, 2) + "," + simulationSteering.ToString(-1, 2);
		columns += "," + gear.ToString() + "," + rpm.ToString(-1, 0) + "," + engine.ToString();
		return columns;
	}

	//------------------------------------------------------------------------------------------------
	//! The clutch, from 0 disengaged to 1 engaged, the brake, the third phantom wheel's rpm and the
	//! helm's push share, which a propeller spins by.
	protected string DrivetrainColumns()
	{
		if (!m_Simulation)
			return "nan,nan,nan,nan";

		string wheelRpm = "nan";
		if (m_iDrivenWheel >= 0)
			wheelRpm = m_Simulation.WheelGetRPM(m_iDrivenWheel).ToString(-1, 0);

		string pushShare = "nan";
		if (m_Helm)
			pushShare = m_Helm.GetPushShare().ToString(-1, 2);

		return m_Simulation.GetClutch().ToString(-1, 2) + "," + m_Simulation.GetBrake().ToString(-1, 2) + "," + wheelRpm + "," + pushShare;
	}

	//------------------------------------------------------------------------------------------------
	//! The reserve buoyancy's lift in the boat's last physics step, as a share of its weight; nan on a
	//! boat without the component.
	protected string ReserveLiftColumn()
	{
		if (!m_Reserve)
			return "nan";

		return m_Reserve.GetLiftShare().ToString(-1, 3);
	}

	//------------------------------------------------------------------------------------------------
	//! How many forward keel points stand above water the sea is rising under at RISING_WATER or
	//! more, and the largest such gap, m: the bow lifting off the face of a wave it rides into. A
	//! point above water the sea is falling under is the bow hanging over the back of a wave and does
	//! not count. nan on a boat with no forward keel points.
	protected string BowKeelColumns(BaseWorld world, vector transform[4])
	{
		if (!m_aBowKeel || m_aBowKeel.IsEmpty())
			return "nan,nan";

		if (!m_aBowKeelWater || m_aBowKeelWater.Count() != m_aBowKeel.Count())
		{
			m_aBowKeelWater = {};
			for (int index = 0; index < m_aBowKeel.Count(); index++)
				m_aBowKeelWater.Insert(NO_WATER);
		}

		int liftedOff;
		float largestGap;
		foreach (int index, vector keelPoint : m_aBowKeel)
		{
			vector point = (keelPoint - m_vCenterOfMass).Multiply4(transform);
			float water;
			if (!SampleWaterHeight(world, point[0], point[1], point[2], water))
			{
				m_aBowKeelWater[index] = NO_WATER;
				continue;
			}

			float last = m_aBowKeelWater[index];
			m_aBowKeelWater[index] = water;
			if (last == NO_WATER)
				continue;

			float gap = point[1] - water;
			if (gap <= 0 || (water - last) / SAMPLE_INTERVAL < RISING_WATER)
				continue;

			liftedOff++;
			largestGap = Math.Max(largestGap, gap);
		}

		return liftedOff.ToString() + "," + largestGap.ToString(-1, 4);
	}

	//------------------------------------------------------------------------------------------------
	//! Native lift points under the water, the stem head's and transom top's freeboards, the transom
	//! keel's depth, then the RMS and peak vertical acceleration since the last row; clears the sums.
	protected string SeakeepingColumns(BaseWorld world, vector transform[4])
	{
		int liftWet;
		foreach (vector liftPoint : m_aLiftPoints)
		{
			if (DepthBelowWater(world, transform, liftPoint) > 0)
				liftWet++;
		}

		float bowTopFreeboard = -DepthBelowWater(world, transform, m_vBowTop);
		float transomTopFreeboard = -DepthBelowWater(world, transform, m_vTransomTop);
		float transomKeelDepth = DepthBelowWater(world, transform, m_vTransomKeel);
		float accelerationRms;
		if (m_iVerticalAccelerationSteps > 0)
			accelerationRms = Math.Sqrt(m_fVerticalAccelerationSquares / m_iVerticalAccelerationSteps);

		string columns = liftWet.ToString() + "," + bowTopFreeboard.ToString(-1, 4) + "," + transomTopFreeboard.ToString(-1, 4) + "," + transomKeelDepth.ToString(-1, 4);
		columns += "," + accelerationRms.ToString(-1, 3) + "," + m_fVerticalAccelerationPeak.ToString(-1, 3);
		m_fVerticalAccelerationSquares = 0;
		m_fVerticalAccelerationPeak = 0;
		m_iVerticalAccelerationSteps = 0;
		return columns;
	}

	//------------------------------------------------------------------------------------------------
	//! Legacy displacement-based estimate and raw ocean query at the stem. This heuristic is not
	//! an independent measurement of rendered water and must not certify height-query agreement.
	//! All columns are nan where the query has no answer.
	protected string DrawnWaterColumns(BaseWorld world, vector transform[4])
	{
		if (!world.IsOcean())
			return "nan,nan,nan,nan,nan";

		vector point = (m_vBowTop - m_vCenterOfMass).Multiply4(transform);
		vector raw = world.GetOceanHeightAndDisplace(point[0], point[2]);
		if (raw[1] < -1e37)
			return "nan,nan,nan,nan,nan";

		bool absolute = Math.AbsFloat(raw[0] - point[0]) < 50 && Math.AbsFloat(raw[2] - point[2]) < 50;
		vector source = point;
		vector displaced = raw;
		for (int step = 0; step < 4; step++)
		{
			float shiftX = displaced[0];
			float shiftZ = displaced[2];
			if (absolute)
			{
				shiftX -= source[0];
				shiftZ -= source[2];
			}

			source = Vector(point[0] - shiftX, 0, point[2] - shiftZ);
			displaced = world.GetOceanHeightAndDisplace(source[0], source[2]);
			if (displaced[1] < -1e37)
				return "nan,nan,nan,nan,nan";
		}

		float freeboard = point[1] - displaced[1];
		float shift = vector.Distance(Vector(source[0], 0, source[2]), Vector(point[0], 0, point[2]));
		return freeboard.ToString(-1, 4) + "," + shift.ToString(-1, 3) + "," + raw[0].ToString(-1, 3) + "," + raw[1].ToString(-1, 4) + "," + raw[2].ToString(-1, 3);
	}

	//------------------------------------------------------------------------------------------------
	//! Depth of a model-space point of the ship below the water over it, negative above it. The
	//! physics transform is centred on the centre of mass.
	protected float DepthBelowWater(BaseWorld world, vector transform[4], vector modelPoint)
	{
		vector point = (modelPoint - m_vCenterOfMass).Multiply4(transform);
		float water;
		SampleWaterHeight(world, point[0], point[1], point[2], water);
		return water - point[1];
	}

	//------------------------------------------------------------------------------------------------
	//! Deepest immersion of the authored aft deck points, m. A dry deck reads zero; an unauthored
	//! deck or an unanswered query reads nan, so the stern-gate sill never stands in for it.
	protected string AftDeckColumn(BaseWorld world, vector transform[4])
	{
		if (!m_aAftDeckPoints || m_aAftDeckPoints.IsEmpty())
			return "nan";

		float deepest;
		foreach (vector deckPoint : m_aAftDeckPoints)
		{
			vector point = (deckPoint - m_vCenterOfMass).Multiply4(transform);
			float water;
			if (!SampleWaterHeight(world, point[0], point[1], point[2], water))
				return "nan";

			deepest = Math.Max(deepest, water - point[1]);
		}

		return deepest.ToString(-1, 4);
	}

	//------------------------------------------------------------------------------------------------
	//! Height of the keel above the highest seabed under the centre of mass and at the ends of the
	//! waterplane ahead and astern of it.
	protected float SeabedClearance(BaseWorld world, vector transform[4], float keelHeight)
	{
		float seabed = -float.MAX;
		array<float> reaches = {m_vWaterplaneMin[2], 0, m_vWaterplaneMax[2]};
		foreach (float reach : reaches)
		{
			vector point = transform[3] + transform[2] * reach;
			seabed = Math.Max(seabed, world.GetSurfaceY(point[0], point[2]));
		}

		return keelHeight - seabed;
	}

	//------------------------------------------------------------------------------------------------
	//! In the driving stages, stops the propulsion once the seabed comes within the shoal
	//! clearance, so a ship that outruns its lane never drives aground.
	protected void UpdateShoalGuard(float clearance)
	{
		if (m_bShoalGuard || m_bWatchOnly || !m_Helm || clearance >= m_fShoalClearance || m_eStage < CBM_EStage.AHEAD)
			return;

		m_bShoalGuard = true;
		m_Helm.SetThrottle(0);
		m_Helm.SetRudder(0);
		CBM_TrialsComponent.Log(string.Format("event=guard slot=%1 stage=%2 t=%3 reason=shoal clearance=%4", m_iSlot, typename.EnumToString(CBM_EStage, m_eStage), m_fStageSeconds, clearance));
	}

	//------------------------------------------------------------------------------------------------
	//! A row per deck cargo entity: its pose in the ship's frame and its speed relative to the deck.
	protected void WriteCargoRows(vector ship[4], Physics shipPhysics)
	{
		foreach (int index, IEntity cargo : m_aCargo)
		{
			string row = m_fRunSeconds.ToString(-1, 3) + "," + typename.EnumToString(CBM_EStage, m_eStage) + "," + m_iSlot.ToString() + "," + index.ToString();
			if (!cargo)
			{
				CBM_TrialsComponent.WriteCargoSample(row + ",,,,,,,deleted");
				continue;
			}

			vector world[4];
			cargo.GetTransform(world);
			vector local[4];
			ToShipFrame(ship, world, local);
			float heading = Math.Atan2(local[2][0], local[2][2]) * Math.RAD2DEG;
			float relativeSpeed;
			Physics physics = cargo.GetPhysics();
			if (physics)
			{
				relativeSpeed = (physics.GetVelocity() - shipPhysics.GetVelocityAt(world[3])).Length();
			}

			row += "," + local[3][0].ToString(-1, 3) + "," + local[3][1].ToString(-1, 3) + "," + local[3][2].ToString(-1, 3);
			row += "," + heading.ToString(-1, 2) + "," + local[1][1].ToString(-1, 4) + "," + relativeSpeed.ToString(-1, 3) + ",ok";
			CBM_TrialsComponent.WriteCargoSample(row);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Fits a plane to the water over the waterplane grid, laid out level on the ship's heading
	//! around its centre of mass, so the fit describes the sea and not the ship's tilt.
	//! \param[out] mean mean water height over the grid
	//! \param[out] waveRoll roll in degrees a hull lying on the fitted plane would take, in the probe's sign
	//! \param[out] wavePitch pitch in degrees a hull lying on the fitted plane would take
	protected void FitWaterplane(BaseWorld world, vector center, float yaw, out float mean, out float waveRoll, out float wavePitch)
	{
		float yawRadians = yaw * Math.DEG2RAD;
		vector across = Vector(Math.Cos(yawRadians), 0, -Math.Sin(yawRadians));
		vector along = Vector(Math.Sin(yawRadians), 0, Math.Cos(yawRadians));
		vector gridCentre = center + across * (m_vWaterplaneCentre[0] - m_vCenterOfMass[0]) + along * (m_vWaterplaneCentre[2] - m_vCenterOfMass[2]);

		float sum;
		float sumX;
		float sumZ;
		int samples;
		foreach (vector offset : m_aWaterplane)
		{
			vector point = gridCentre + across * offset[0] + along * offset[2];
			float water;
			if (!SampleWaterHeight(world, point[0], center[1], point[2], water))
				continue;

			sum += water;
			sumX += offset[0] * water;
			sumZ += offset[2] * water;
			samples++;
		}

		if (samples == 0 || samples != m_aWaterplane.Count())
		{
			mean = 0;
			waveRoll = 0;
			wavePitch = 0;
			return;
		}

		mean = sum / samples;
		waveRoll = -Math.Atan2(sumX, m_fSumX2) * Math.RAD2DEG;
		wavePitch = Math.Atan2(sumZ, m_fSumZ2) * Math.RAD2DEG;
	}

	//------------------------------------------------------------------------------------------------
	//! Water surface height at x and z, using the same native query as buoyancy.
	//! \param referenceY height the query starts under; the query only answers for submerged points
	//! \return false when neither the water query nor the ocean reports water there
	static bool SampleWaterHeight(BaseWorld world, float x, float referenceY, float z, out float height)
	{
		vector probe = Vector(x, Math.Min(world.GetOceanBaseHeight(), referenceY) - WATER_PROBE_DEPTH, z);
		vector surface;
		EWaterSurfaceType surfaceType;
		vector waterTransform[4];
		vector extents;
		if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, waterTransform, extents))
		{
			height = surface[1];
			return true;
		}

		if (world.IsOcean())
		{
			height = world.GetOceanHeight(x, z);
			return true;
		}

		return false;
	}
}
