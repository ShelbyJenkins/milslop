[BaseContainerProps(), SCR_BaseContainerCustomTitleField("m_sName")]
class MS_SaintPierreLanding
{
	[Attribute("", UIWidgets.EditBox, "Shown in the log.")]
	string m_sName;

	[Attribute("0 0 0", UIWidgets.Coords, "Hull origin, world metres.")]
	vector m_vPosition;

	[Attribute("0 0 0", UIWidgets.Coords, "Hull yaw, pitch and roll, degrees.")]
	vector m_vYawPitchRoll;

	[Attribute("0", UIWidgets.EditBox, "Speed ahead in m/s. Zero for a resting place.", "0 50 0.1")]
	float m_fSpeed;

	[Attribute("0", UIWidgets.Slider, "Damage and water in each hull compartment, as a fraction.", "0 1 0.01")]
	float m_fHullWater;

	[Attribute("0", UIWidgets.Slider, "Damage and water in the engine compartment, as a fraction.", "0 1 0.01")]
	float m_fEngineWater;
}

[EntityEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Moves the Saint-Pierre ship to one of the places it came to rest on the beach and logs what physics costs while it lies there.")]
class MS_SaintPierreBeachTestEntityClass : GenericEntityClass {}

class MS_SaintPierreBeachTestEntity : GenericEntity
{
	protected static const string SHIP = "MS_SaintPierreShip";
	protected static const float REPORT_SECONDS = 2;
	protected static const float READY_SECONDS = 20;
	protected static const float UNDER_WAY_SECONDS = 3;

	[Attribute("1", UIWidgets.EditBox, "Landing to place the ship at, counted from 1 in Landings.", "1 99 1")]
	protected int m_iLanding;

	[Attribute("", UIWidgets.Object, "Where the ship came to rest in Saint-Pierre matches, nearest the sea first.")]
	protected ref array<ref MS_SaintPierreLanding> m_aLandings;

	protected static MS_SaintPierreBeachTestEntity s_Current;
	protected IEntity m_Ship;
	protected bool m_bPlaced;
	protected bool m_bStopped;
	protected bool m_bAwake;
	protected float m_fElapsed;
	protected float m_fUnderWay;
	protected float m_fPlacedAt;
	protected float m_fWindow;
	protected int m_iPhysicsStarted = -1;
	protected int m_iPhysicsMs;
	protected int m_iSteps;
	protected int m_iFrames;

	void MS_SaintPierreBeachTestEntity(IEntitySource src, IEntity parent)
	{
		if (SCR_Global.IsEditMode()) return;
		// A runner visits every landing in turn without editing the world.
		string landing;
		if (System.GetCLIParam("msBeachLanding", landing)) m_iLanding = landing.ToInt();
		SetEventMask(EntityEvent.FRAME);
		SetFlags(EntityFlags.ACTIVE, false);
		s_Current = this;
	}

	void ~MS_SaintPierreBeachTestEntity()
	{
		if (s_Current == this) s_Current = null;
	}

	//! Wall time between the world's own update points around physics.
	static void Sample(BaseWorld world, WorldSystemPoint point)
	{
		if (!s_Current || s_Current.GetWorld() != world) return;
		if (point == WorldSystemPoint.BeforePhysics) s_Current.m_iPhysicsStarted = System.GetTickCount();
		else if (point == WorldSystemPoint.SimulatePhysics) s_Current.m_iSteps++;
		else if (point == WorldSystemPoint.AfterPhysics && s_Current.m_iPhysicsStarted != -1)
		{
			s_Current.m_iPhysicsMs += System.GetTickCount() - s_Current.m_iPhysicsStarted;
			s_Current.m_iPhysicsStarted = -1;
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bStopped || !Replication.IsServer()) return;
		m_fElapsed += timeSlice;
		m_fWindow += timeSlice;
		m_iFrames++;
		if (!m_bPlaced)
		{
			Place(timeSlice);
			return;
		}
		bool awake = CBM_ShipMotionComponent.IsSimulated(m_Ship.GetPhysics());
		if (awake != m_bAwake || m_fWindow >= REPORT_SECONDS) Report();
		m_bAwake = awake;
	}

	//! The ship sets off from where the arena authors it, so its route is laid as in a match, and is
	//! moved once it is under way. Physics Moorings floats a hull at spawn wherever it is authored, and
	//! an engine that starts away from the route makes the navigation plan a return to it.
	protected void Place(float timeSlice)
	{
		if (!m_aLandings || m_iLanding < 1 || m_iLanding > m_aLandings.Count())
		{
			Fail(string.Format("Landing %1 is not in Landings", m_iLanding));
			return;
		}
		if (!m_Ship) m_Ship = GetWorld().FindEntityByName(SHIP);
		if (!m_Ship)
		{
			Fail("no entity named " + SHIP);
			return;
		}
		CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(m_Ship.FindComponent(CBM_FloodingComponent));
		MP_VehicleNavigationDriver route = MP_VehicleSequenceComponent.FindNavigation(m_Ship);
		CarControllerComponent engine = CarControllerComponent.Cast(m_Ship.FindComponent(CarControllerComponent));
		if (!flooding || !flooding.IsReady() || !route || !route.IsRunning() || !route.GetPath() || !engine || !engine.IsEngineOn())
		{
			if (m_fElapsed > READY_SECONDS) Fail("the ship's flooding, route or engine did not start");
			return;
		}
		m_fUnderWay += timeSlice;
		if (m_fUnderWay < UNDER_WAY_SECONDS) return;
		MS_SaintPierreLanding landing = m_aLandings[m_iLanding - 1];
		vector pose[4];
		Math3D.AnglesToMatrix(landing.m_vYawPitchRoll, pose);
		pose[3] = landing.m_vPosition;
		m_Ship.SetWorldTransform(pose);
		m_Ship.Update();
		Physics body = m_Ship.GetPhysics();
		body.SetVelocity(pose[2] * landing.m_fSpeed);
		body.SetAngularVelocity(vector.Zero);
		flooding.SetCompartmentHealth(1 - landing.m_fHullWater, 1 - landing.m_fEngineWater);
		for (int index = 0; index < flooding.GetCompartmentCount(); index++)
		{
			float water = landing.m_fHullWater;
			if (flooding.IsEngineCompartment(index)) water = landing.m_fEngineWater;
			flooding.SetCompartmentFlooding(index, water);
		}
		m_bPlaced = true;
		m_bAwake = true;
		m_fPlacedAt = m_fElapsed;
		ResetWindow();
		PrintFormat("MS_BEACH event=placed landing=%1 name=%2 position=%3", m_iLanding, landing.m_sName, pose[3]);
	}

	protected void Report()
	{
		string state = "held";
		if (m_bAwake) state = "awake";
		float stepMs = m_iPhysicsMs / (float)Math.Max(1, m_iSteps);
		float frameMs = m_iPhysicsMs / (float)Math.Max(1, m_iFrames);
		float fps = m_iFrames / m_fWindow;
		float since = m_fElapsed - m_fPlacedAt;
		float drift = vector.Distance(m_Ship.GetOrigin(), m_aLandings[m_iLanding - 1].m_vPosition);
		float speed = m_Ship.GetPhysics().GetVelocity().Length();
		PrintFormat("MS_BEACH landing=%1 state=%2 since_placed_s=%3 physics_ms_step=%4 physics_ms_frame=%5 fps=%6 drift_m=%7 speed=%8", m_iLanding, state, since.ToString(-1, 1), stepMs.ToString(-1, 2), frameMs.ToString(-1, 2), fps.ToString(-1, 1), drift.ToString(-1, 2), speed.ToString(-1, 2));
		ResetWindow();
	}

	protected void ResetWindow()
	{
		m_fWindow = 0;
		m_iPhysicsMs = 0;
		m_iSteps = 0;
		m_iFrames = 0;
	}

	protected void Fail(string reason)
	{
		m_bStopped = true;
		PrintFormat("MS_BEACH event=failed reason=%1", reason, level: LogLevel.ERROR);
	}
}

// Mil Slop Core and Catalina Boat Mixer already give this system the points around physics and each step.
modded class FuelConsumptionSystem
{
	override protected void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		MS_SaintPierreBeachTestEntity.Sample(GetWorld(), args.GetPoint());
		super.OnUpdatePoint(args);
	}
}
