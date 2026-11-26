enum MP_EAircraftRouteState
{
	RUNNING,
	COMPLETED,
	FAILED,
	STOPPED,
	LANDING,
	LANDED
}

// One aircraft's progress. The route component owns updates; consumers own crew,
// recovery and the next action after completion.
class MP_AircraftRoute
{
	IEntity m_Aircraft;
	float m_fProgress;
	float m_fProgressAt;
	MP_EAircraftRouteState m_eState = MP_EAircraftRouteState.RUNNING;
	ref MP_AircraftPilot m_Flight;

	bool IsRunning() { return m_eState == MP_EAircraftRouteState.RUNNING || IsLanding(); }
	bool IsLanding() { return m_eState == MP_EAircraftRouteState.LANDING; }
	bool IsCompleted() { return m_eState == MP_EAircraftRouteState.COMPLETED; }
	// Horizontal distance reached along the line handed to Start.
	float GetProgress() { return m_fProgress; }

	// Call from the completion event to continue with landing or other guidance.
	MP_AircraftPilot TakeFlight()
	{
		if (!IsCompleted()) return null;
		MP_AircraftPilot flight = m_Flight;
		m_Flight = null;
		return flight;
	}

	void Stop()
	{
		if (IsRunning()) m_eState = MP_EAircraftRouteState.STOPPED;
		if (m_Flight) m_Flight.Stop();
		m_Flight = null;
	}
}

void MP_AircraftRouteCompletedMethod(MP_AircraftRoute route);
typedef func MP_AircraftRouteCompletedMethod;
typedef ScriptInvokerBase<MP_AircraftRouteCompletedMethod> MP_AircraftRouteCompletedInvoker;
void MP_AircraftRouteFailedMethod(MP_AircraftRoute route, string reason);
typedef func MP_AircraftRouteFailedMethod;
typedef ScriptInvokerBase<MP_AircraftRouteFailedMethod> MP_AircraftRouteFailedInvoker;

[ComponentEditorProps(category: "GameScripted/MotorPool/Flight", description: "Flies aircraft along a line of world points that the consumer supplies, then lands or releases them. Consumers supply aircraft and ready pilots.")]
class MP_AircraftRouteComponentClass : ScriptComponentClass {}

class MP_AircraftRouteComponent : ScriptComponent
{
	[Attribute("500", UIWidgets.EditBox, "Fail a flight that strays farther than this from its line, measured horizontally. Aircraft aim ahead and cut bends, so allow for the turn radius.", "1 5000 1", category: "MotorPool/Aircraft Route")]
	protected float m_fOffCourseDistance;
	[Attribute("35", UIWidgets.EditBox, "Maximum commanded bank in degrees.", "5 45 1", category: "MotorPool/Aircraft Route")]
	protected float m_fMaximumBank;
	[Attribute("250", UIWidgets.EditBox, "Maximum guided height above terrain in metres, using sea level over water. Terrain following aims below this limit and looks ahead for hills. Aircraft descend toward the limit after terrain drops; their flight model can briefly carry them above it. Applies to bots, including landing approaches.", "50 2000 10", category: "MotorPool/Aircraft Route")]
	protected float m_fMaximumHeightAboveTerrain;
	[Attribute("180", UIWidgets.EditBox, "Fail a flight whose progress along its line stalls for this many seconds. Zero disables the limit.", "0 3600 1", category: "MotorPool/Aircraft Route")]
	protected float m_fProgressTimeout;
	[Attribute("50", UIWidgets.EditBox, "Commanded speed in m/s when the departure is not an airborne MotorPool pad.", "1 300 1", category: "MotorPool/Aircraft Route")]
	protected float m_fSpeed;
	[Attribute("0.75", UIWidgets.Slider, "Cruise throttle when the departure is not an airborne MotorPool pad.", "0 1 0.01", category: "MotorPool/Aircraft Route")]
	protected float m_fThrottle;
	[Attribute("5", UIWidgets.EditBox, "Sets aircraft apart. Each flies up to this percentage faster or slower than its commanded speed, and each time it has flown the distance it aims ahead, it aims to a random side of its line by a new random share of that distance, between 1 percent and this percentage. Zero flies the line itself at the commanded speed.", "0 20 0.5", category: "MotorPool/Aircraft Route")]
	protected float m_fVariation;
	[Attribute("", UIWidgets.EditBox, "Optional runway marker to approach after the line ends. Parent the marker to a moving platform to land on it. Blank releases controls at route completion.", category: "MotorPool/Aircraft Route/Arrival")]
	protected string m_sLandingTarget;
	[Attribute("0 0.3 0", UIWidgets.Coords, "Aircraft origin at touchdown, in the landing marker's local coordinates.", category: "MotorPool/Aircraft Route/Arrival")]
	protected vector m_vTouchdownOffset;
	[Attribute("45", UIWidgets.EditBox, "Landing approach airspeed in metres per second.", "1 300 1", category: "MotorPool/Aircraft Route/Arrival")]
	protected float m_fApproachSpeed;
	[Attribute("3.5", UIWidgets.EditBox, "Landing glide slope in degrees.", "1 10 0.1", category: "MotorPool/Aircraft Route/Arrival")]
	protected float m_fGlideSlope;

	protected ref array<ref MP_AircraftRoute> m_aFlights = {};
	protected ref MP_AircraftRouteCompletedInvoker m_OnCompleted = new MP_AircraftRouteCompletedInvoker();
	protected ref MP_AircraftRouteFailedInvoker m_OnFailed = new MP_AircraftRouteFailedInvoker();

	MP_AircraftRouteCompletedInvoker GetOnCompleted() { return m_OnCompleted; }
	MP_AircraftRouteFailedInvoker GetOnFailed() { return m_OnFailed; }
	float GetMaximumBank() { return m_fMaximumBank; }
	float GetMaximumHeightAboveTerrain() { return m_fMaximumHeightAboveTerrain; }
	bool HasLandingTarget() { return !m_sLandingTarget.IsEmpty(); }

	bool Validate(out string reason)
	{
		reason = string.Empty;
		if (!m_sLandingTarget.IsEmpty() && (!GetOwner().GetWorld().FindEntityByName(m_sLandingTarget)
			|| m_fApproachSpeed <= 0 || m_fGlideSlope <= 0))
		{
			reason = "aircraft route requires a valid landing marker, approach speed and glide slope";
			return false;
		}
		if (m_fOffCourseDistance <= 0 || m_fSpeed <= 0)
		{
			reason = "aircraft route requires positive off-course distance and speed";
			return false;
		}
		return true;
	}

	// Start after boarding. The departure pad supplies speed, throttle and the
	// altitude policy. Aircraft on one course share its line, each joining at its own
	// distance; less than a metre left goes straight to the landing approach.
	MP_AircraftRoute Start(IEntity aircraft, IEntity departure, notnull MP_AircraftLine line, float from, IEntity driver = null, SCR_AIGroup group = null)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient() || !aircraft || !departure) return null;
		string reason;
		if (!Validate(reason))
		{
			PrintFormat("MP_AIRCRAFT_ROUTE event=invalid reason=%1", reason, level: LogLevel.ERROR);
			return null;
		}
		bool hasLine = line.Covers(from);
		if (!hasLine && m_sLandingTarget.IsEmpty()) return null;
		MP_AircraftRoute route = new MP_AircraftRoute();
		route.m_Flight = new MP_AircraftPilot();
		if (!route.m_Flight.Start(aircraft, driver, group)) return null;
		route.m_Flight.SetMaximumHeightAboveTerrain(m_fMaximumHeightAboveTerrain);
		route.m_Aircraft = aircraft;
		route.m_fProgress = from;
		route.m_fProgressAt = Now();
		if (!hasLine)
		{
			CompleteRoute(route);
		}
		else
		{
			float speed = m_fSpeed;
			float throttle = m_fThrottle;
			MP_AirborneAirplanePadEntity pad = MP_AirborneAirplanePadEntity.Cast(departure);
			if (pad)
			{
				speed = pad.GetAirSpeed();
				throttle = pad.GetAirThrottle();
			}
			// Aircraft that start together spread out along the line.
			speed *= 1 + Math.RandomFloat(-m_fVariation, m_fVariation) / 100;
			MP_AircraftLegComponent altitude = MP_AircraftLegComponent.Cast(departure.FindComponent(MP_AircraftLegComponent));
			route.m_Flight.FollowLine(line, from, altitude, speed, throttle, m_fMaximumBank, m_fVariation);
		}
		if (m_aFlights.IsEmpty()) GetGame().GetCallqueue().CallLater(UpdateRoutes, 250, true);
		m_aFlights.Insert(route);
		return route;
	}

	protected float Now() { return GetOwner().GetWorld().GetWorldTime() / 1000.0; }

	protected void UpdateRoutes()
	{
		// Callbacks may start another flight or delete this route's owner.
		array<ref MP_AircraftRoute> flights = {};
		foreach (MP_AircraftRoute activeRoute : m_aFlights)
			flights.Insert(activeRoute);
		foreach (MP_AircraftRoute route : flights)
		{
			if (route.IsRunning()) UpdateRoute(route);
			if (!route.IsRunning()) m_aFlights.RemoveItem(route);
		}
		if (m_aFlights.IsEmpty()) GetGame().GetCallqueue().Remove(UpdateRoutes);
	}

	protected void Fail(MP_AircraftRoute route, string reason)
	{
		route.m_eState = MP_EAircraftRouteState.FAILED;
		route.Stop();
		m_OnFailed.Invoke(route, reason);
	}

	protected void UpdateRoute(MP_AircraftRoute route)
	{
		// Landing guidance gives up the controls once it has parked the aircraft.
		if (route.IsLanding() && route.m_Flight && route.m_Flight.HasParked())
		{
			route.m_eState = MP_EAircraftRouteState.LANDED;
			return;
		}
		if (!route.m_Flight || !route.m_Flight.m_Adapter || !route.m_Flight.CanControl())
		{
			Fail(route, "flight_control_lost");
			return;
		}
		if (route.IsLanding()) return;
		// Record progress first so a failure handler sees how far the flight got.
		float progress = route.m_Flight.GetProgress();
		if (progress > route.m_fProgress)
		{
			route.m_fProgress = progress;
			route.m_fProgressAt = Now();
		}
		float offset = route.m_Flight.GetOffset();
		if (offset > m_fOffCourseDistance)
		{
			PrintFormat("MP_AIRCRAFT_ROUTE event=off_course offset_metres=%1 progress_metres=%2", offset, route.m_fProgress, level: LogLevel.DEBUG);
			Fail(route, "off_course");
			return;
		}
		if (m_fProgressTimeout > 0 && Now() - route.m_fProgressAt > m_fProgressTimeout)
		{
			Fail(route, "no_progress");
			return;
		}
		if (progress >= route.m_Flight.GetLineLength() - 1) CompleteRoute(route);
	}

	protected void CompleteRoute(MP_AircraftRoute route)
	{
		route.m_eState = MP_EAircraftRouteState.COMPLETED;
		m_OnCompleted.Invoke(route);
		// An explicit completion callback may take the pilot instead.
		if (!route.m_Flight) return;
		if (m_sLandingTarget.IsEmpty()) { route.Stop(); return; }
		MP_AircraftLandingTarget target = new MP_AircraftLandingTarget();
		target.m_Marker = GetOwner().GetWorld().FindEntityByName(m_sLandingTarget);
		if (!target.m_Marker) { Fail(route, "landing_marker_missing"); return; }
		route.m_Flight.Land(target, m_vTouchdownOffset, m_fApproachSpeed, m_fGlideSlope);
		route.m_eState = MP_EAircraftRouteState.LANDING;
		MP_VehicleGunfireComponent guns = MP_VehicleGunfireComponent.Cast(route.m_Aircraft.FindComponent(MP_VehicleGunfireComponent));
		if (guns) guns.SetBotPilot(null);
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(UpdateRoutes);
		foreach (MP_AircraftRoute route : m_aFlights) route.Stop();
		m_aFlights.Clear();
		super.OnDelete(owner);
	}
}
