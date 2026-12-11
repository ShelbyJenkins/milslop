[ComponentEditorProps(category: "GameScripted/MotorPool", description: "A seated AI follows a course with native waypoints along it on land and scripted control into and through water. Uses native vehicle propulsion; add-ons can adapt their own handling.")]
class MP_VehicleNavigationComponentClass : ScriptComponentClass {}

class MP_VehicleNavigationComponent : ScriptComponent
{
	[Attribute(desc: "Course and scripted speed for standalone native-vehicle navigation. Start Time and Stop Time are measured from Start(), after the pilot is seated. Stop Time 0 disables the timer. Native AI chooses its own speed.")]
	protected ref MP_VehiclePath m_Path;
	[Attribute("0", UIWidgets.CheckBox, "Hold full throttle during scripted navigation. Stop At End still applies when enabled. Path Speed remains the steering and travel-time estimate. Native ground driving is unchanged.")]
	protected bool m_bFullThrottle;
	[Attribute("1", UIWidgets.CheckBox, "Brake at the end of an open path under scripted control. Disable to keep following its final heading at the configured speed or full throttle. Closed paths are unaffected; native AI back on land drives past the end and stops at its last waypoint.")]
	protected bool m_bStopAtEnd;
	[Attribute("-1", UIWidgets.EditBox, "Index of the last native waypoint, on dry land before the water. 0 is the course start. Scripted navigation takes over within Handover Distance of this point. -1 starts with scripted navigation.", "-1 1000 1")]
	protected int m_iLastGroundPoint;
	[Attribute("-1", UIWidgets.EditBox, "Dry, navmeshed course point after the water. Native AI resumes once the vehicle has passed it with its wheels confirmed on dry land, and drives the remaining ground waypoints. -1 disables the return handover.", "-1 1000 1")]
	protected int m_iReturnGroundPoint;
	[Attribute("25", UIWidgets.EditBox, "Metres before the final dry waypoint to take control from native AI. Scripted control also takes over when native AI cannot reach that waypoint from within this distance and one Waypoint Lead of it. Keep the approach and water entry straight.", "16 100 1")]
	protected float m_fHandoverDistance;
	[Attribute("60", UIWidgets.EditBox, "Metres ahead along the course where native AI's one waypoint stands. Native AI brakes to a stop at a waypoint it reaches, so the waypoint moves on before then. It waits at a sharp turn until the vehicle is close, so native AI does not cut the corner.", "30 300 1")]
	protected float m_fWaypointLead;
	[Attribute("20", UIWidgets.EditBox, "Metres between native waypoint updates. The target moves sooner when the vehicle is within 20 m along the course.", "5 100 1")]
	protected float m_fWaypointSpacing;
	[Attribute("60", UIWidgets.EditBox, "A supplied course runs on along its last leg by this many metres, so the vehicle passes its last point at speed. It stops there unless given a new course.", "0 500 1")]
	protected float m_fOverrun;
	[Attribute("12", UIWidgets.EditBox, "Full steering turning radius in metres. Handling adapters can supply a measured radius.", "1 500 0.1")]
	protected float m_fTurnRadius;
	[Attribute("3", UIWidgets.EditBox, "Seconds ahead to steer during scripted navigation.", "0.5 10 0.1")]
	protected float m_fLookAhead;
	[Attribute("5", UIWidgets.EditBox, "Each start scales this vehicle's scripted throttle and steering by its own random factor within plus or minus this percentage, and moves each point of a supplied course sideways by a random share of the leg before it, within the same percentage, so automated vehicles do not all drive alike.", "0 50 1")]
	protected float m_fVariation;


	protected ref MP_VehicleNavigationDriver m_Driver;
	protected static ref array<MP_VehicleNavigationComponent> s_Components = {};

	MP_VehicleNavigationDriver GetDriver()
	{
		if (!m_Driver)
		{
			m_Driver = new MP_VehicleNavigationDriver();
			m_Driver.m_Owner = GetOwner();
			ConfigureDriver();
		}
		return m_Driver;
	}

	protected void ConfigureDriver()
	{
		m_Driver.m_Path = m_Path;
		m_Driver.m_bFullThrottle = m_bFullThrottle;
		m_Driver.m_bStopAtEnd = m_bStopAtEnd;
		m_Driver.m_iLastGroundPoint = m_iLastGroundPoint;
		m_Driver.m_iReturnGroundPoint = m_iReturnGroundPoint;
		m_Driver.m_fHandoverDistance = m_fHandoverDistance;
		m_Driver.m_fWaypointLead = m_fWaypointLead;
		m_Driver.m_fWaypointSpacing = m_fWaypointSpacing;
		m_Driver.m_fOverrun = m_fOverrun;
		m_Driver.m_fTurnRadius = m_fTurnRadius;
		m_Driver.m_fLookAhead = m_fLookAhead;
		m_Driver.m_fVariation = m_fVariation;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient()) return;
		GetDriver().InitializeVehicle();
		s_Components.Insert(this);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	static MP_VehicleNavigationComponent FindNavigation(IEntity vehicle)
	{
		if (!vehicle) return null;
		MP_VehicleNavigationComponent navigation = MP_VehicleNavigationComponent.Cast(vehicle.FindComponent(MP_VehicleNavigationComponent));
		if (navigation) return navigation;
		for (IEntity child = vehicle.GetChildren(); child; child = child.GetSibling())
		{
			navigation = MP_VehicleNavigationComponent.Cast(child.FindComponent(MP_VehicleNavigationComponent));
			if (navigation) return navigation;
		}
		return null;
	}

	static IEntityComponentSource FindNavigationSource(Resource vehicle)
	{
		IEntitySource source = SCR_BaseContainerTools.FindEntitySource(vehicle);
		IEntityComponentSource navigation = SCR_BaseContainerTools.FindComponentSource(source, MP_VehicleNavigationComponent);
		for (int index = 0; source && !navigation && index < source.GetNumChildren(); index++)
			navigation = SCR_BaseContainerTools.FindComponentSource(IEntitySource.Cast(source.GetChild(index)), MP_VehicleNavigationComponent);
		return navigation;
	}

	void CopyConfigurationTo(MP_VehicleNavigationComponent next)
	{
		GetDriver().CopyConfigurationTo(next.GetDriver());
	}

	IEntity GetVehicle() { return GetDriver().GetVehicle(); }
	bool InitializeVehicle() { return GetDriver().InitializeVehicle(); }
	MP_VehiclePath GetPath() { return GetDriver().GetPath(); }
	bool IsRunning() { return GetDriver().IsRunning(); }
	bool HasArrived() { return GetDriver().HasArrived(); }
	bool UsesScriptedControls() { return GetDriver().UsesScriptedControls(); }
	bool Start(IEntity pilot, SCR_AIGroup group = null) { return GetDriver().Start(pilot, group); }
	bool StartSequence(MP_VehicleSequenceRule rule) { return GetDriver().StartSequence(rule); }
	bool SetEngineRunning(bool running) { return GetDriver().SetEngineRunning(running); }
	bool StartCourse(IEntity pilot, SCR_AIGroup group, notnull array<vector> points) { return GetDriver().StartCourse(pilot, group, points); }
	bool StartDirectCourse(IEntity pilot, SCR_AIGroup group, notnull array<vector> points, bool stopAtEnd, float speedKmh, float throttle)
	{
		return GetDriver().StartDirectCourse(pilot, group, points, stopAtEnd, speedKmh, throttle);
	}
	bool TakeOverFailedMove() { return GetDriver().TakeOverFailedMove(); }
	void Stop(bool pauseDriver = true) { if (m_Driver) m_Driver.Stop(pauseDriver); }
	void Drive(float timeSlice) { GetDriver().Drive(timeSlice); }

	// Entity simulation events run too late for native vehicle controls to consume reliably.
	static void BeforePhysics(BaseWorld world, float timeSlice)
	{
		foreach (MP_VehicleNavigationComponent navigation : s_Components)
		{
			if (!navigation.m_Driver || !navigation.m_Driver.IsRunning() || navigation.GetOwner().GetWorld() != world) continue;
			navigation.m_Driver.Simulate(timeSlice);
		}
	}
	override void EOnFrame(IEntity owner, float timeSlice) { if (m_Driver) m_Driver.Update(timeSlice); }
	override void OnDelete(IEntity owner)
	{
		s_Components.RemoveItem(this);
		if (m_Driver) m_Driver.Shutdown();
		super.OnDelete(owner);
	}
}
