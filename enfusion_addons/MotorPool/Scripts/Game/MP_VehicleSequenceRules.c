[BaseContainerProps(visible: false, insertable: false)]
class MP_VehicleSequenceRule
{
	[Attribute("0", UIWidgets.EditBox, "Seconds since the sequence starts.", params: "0 inf 0.1")]
	float m_fStartTime;
}

[BaseContainerProps()]
class MP_ControlRule : MP_VehicleSequenceRule
{
	[Attribute("10", UIWidgets.EditBox, "Seconds since sequence start when this movement ends. Must be later than Start Time.", params: "0 inf 0.1")]
	float m_fStopTime;
	[Attribute("1", UIWidgets.CheckBox, "Run the engine during this rule. Off stops the engine and coasts.")]
	bool m_bEngineRunning;
	[Attribute("0", UIWidgets.Slider, "Throttle: -1 reverse, 0 idle, 1 forward.", params: "-1 1 0.01")]
	float m_fThrottle;
	[Attribute("0", UIWidgets.Slider, "Steering: -1 left/port, 0 centred, 1 right/starboard.", params: "-1 1 0.01")]
	float m_fSteering;
}

[BaseContainerProps()]
class MP_RandomControlRule : MP_VehicleSequenceRule
{
	[Attribute("10", UIWidgets.EditBox, "Seconds since sequence start when this movement ends.", params: "0 inf 0.1")]
	float m_fStopTime;
	[Attribute("1", UIWidgets.CheckBox, "Run the engine during this rule. Off stops the engine and coasts.")]
	bool m_bEngineRunning;
	[Attribute("0", UIWidgets.Slider, "Minimum throttle percent, sampled once per sequence instance.", params: "-100 100 1")]
	float m_fMinThrustPercent;
	[Attribute("0", UIWidgets.Slider, "Maximum throttle percent. Equal bounds give a fixed value; reversed bounds are accepted.", params: "-100 100 1")]
	float m_fMaxThrustPercent;
	[Attribute("0", UIWidgets.Slider, "Minimum steering percent, sampled independently of throttle.", params: "-100 100 1")]
	float m_fMinSteeringPercent;
	[Attribute("0", UIWidgets.Slider, "Maximum steering percent.", params: "-100 100 1")]
	float m_fMaxSteeringPercent;

	MP_ControlRule CreateControlRule()
	{
		MP_ControlRule rule = new MP_ControlRule();
		rule.m_fStartTime = m_fStartTime;
		rule.m_fStopTime = m_fStopTime;
		rule.m_bEngineRunning = m_bEngineRunning;
		rule.m_fThrottle = SampleInput(m_fMinThrustPercent, m_fMaxThrustPercent);
		rule.m_fSteering = SampleInput(m_fMinSteeringPercent, m_fMaxSteeringPercent);
		return rule;
	}

	protected float SampleInput(float minimum, float maximum)
	{
		float lower = Math.Clamp(Math.Min(minimum, maximum), -100, 100);
		float upper = Math.Clamp(Math.Max(minimum, maximum), -100, 100);
		if (lower == upper) return lower * 0.01;
		return Math.RandomFloatInclusive(lower, upper) * 0.01;
	}
}

[BaseContainerProps(visible: false, insertable: false)]
class MP_PathRule : MP_VehicleSequenceRule
{
	float m_fStopTime;
	float m_fSpeed;
	bool m_bStopAtEnd;
	ref MP_VehiclePath m_Path = new MP_VehiclePath();

	string ReadPath(IEntity owner, IEntity vehicle = null)
	{
		m_Path.m_fStartTime = 0;
		m_Path.m_fStopTime = 0;
		m_Path.m_fSpeed = m_fSpeed;
		MP_VehicleRouteEntity route = MP_VehicleRouteEntity.Cast(owner);
		if (!route) return "the sequence must use a vehicle route entity";
		array<vector> points = {};
		array<float> speeds = {};
		array<float> throttles = {};
		string problem = route.Build(m_fSpeed, points, speeds, null, throttles, null, vehicle);
		if (!problem.IsEmpty()) return problem;
		problem = m_Path.SetPoints(points);
		MP_VehicleSequenceComponent sequence = route.GetSequence();
		m_Path.m_bClosed = sequence && sequence.IsRouteLooped();
		m_Path.m_aSpeeds.Copy(speeds);
		m_Path.m_aThrottles.Copy(throttles);
		if (problem.IsEmpty() && vehicle) m_Path.m_fProgress = m_Path.DistanceAtPosition(vehicle.GetOrigin());
		return problem;
	}
}

[BaseContainerProps(visible: false, insertable: false)]
class MP_VehicleSequenceAction
{
	[Attribute("0", UIWidgets.EditBox, "Seconds after sequence start in Events, after arrival in Arrival Events, or after passing a route marker.", params: "0 inf 0.1")]
	float m_fStartTime;
	bool m_bOnArrival;

	MP_VehiclePath m_TriggerPath;
	float m_fRouteDistance;
	float m_fTriggeredAt = -1;

	//! False retries initialization for up to five seconds; true finishes or skips this action.
	bool Apply(IEntity vehicle, out string reason) { return true; }
}

[BaseContainerProps()]
class MP_EngineRule : MP_VehicleSequenceAction
{
	[Attribute("1", UIWidgets.CheckBox, "Start or stop the engine once. A concurrent movement rule owns engine state while it runs.")]
	bool m_bEngineRunning;

	override bool Apply(IEntity vehicle, out string reason)
	{
		reason = "Vehicle engine is not ready";
		MP_VehicleNavigationDriver navigation = MP_VehicleSequenceComponent.FindNavigation(vehicle);
		if (navigation) return navigation.SetEngineRunning(m_bEngineRunning);
		return SetNativeEngineRunning(vehicle, m_bEngineRunning);
	}

	static bool SetNativeEngineRunning(IEntity vehicle, bool running)
	{
		CarControllerComponent controller = CarControllerComponent.Cast(vehicle.FindComponent(CarControllerComponent));
		if (!controller || Replication.IsClient()) return false;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(vehicle);
		if (seat && MP_VehicleCrew.IsPlayer(seat.GetOccupant())) return true;
		if (running)
		{
			if (!controller.IsEngineOn()) controller.StartEngine();
			return controller.IsEngineOn();
		}
		controller.CancelStart();
		controller.StopEngine(false);
		return true;
	}
}

[BaseContainerProps()]
class MP_ThrottleRule : MP_VehicleSequenceAction
{
	[Attribute("100", UIWidgets.Slider, "Cruise throttle percent for the rest of the route, replacing Default Throttle Percent and waypoint throttles. Zero coasts; 100 is full ahead.", params: "0 100 1")]
	float m_fThrottlePercent;

	override bool Apply(IEntity vehicle, out string reason)
	{
		reason = "Vehicle is not following a throttle route";
		MP_VehicleNavigationDriver navigation = MP_VehicleSequenceComponent.FindNavigation(vehicle);
		if (!navigation || !navigation.GetPath()) return false;
		MP_VehiclePath path = navigation.GetPath();
		if (path.m_aThrottles.Count() != path.m_aPoints.Count()) return false;
		for (int point = 0; point < path.m_aThrottles.Count(); point++)
			path.m_aThrottles[point] = m_fThrottlePercent * 0.01;
		path.m_iSlowPoint = -1;
		return true;
	}
}

[BaseContainerProps()]
class MP_FireRule : MP_VehicleSequenceAction
{
	[Attribute("40", UIWidgets.ComboBox, "Set native fire/smoke once on the default hit zone. NONE extinguishes; BURNING causes damage.", enums: ParamEnumArray.FromEnum(SCR_EBurningState))]
	SCR_EBurningState m_eFireState;

	override bool Apply(IEntity vehicle, out string reason)
	{
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(vehicle);
		SCR_FlammableHitZone zone;
		if (damage) zone = SCR_FlammableHitZone.Cast(damage.GetDefaultHitZone());
		if (!zone) { reason = "Vehicle has no flammable default hit zone"; return false; }
		if (m_eFireState == SCR_EBurningState.NONE) zone.StopDestructionFire();
		else zone.SetFireState(m_eFireState);
		return true;
	}
}

[BaseContainerProps()]
class MP_HealthRule : MP_VehicleSequenceAction
{
	[Attribute("100", UIWidgets.Slider, "Remaining health percent on the native default hit zone. Cannot revive a wreck. Add-ons may derive this zone from their own damage model; use their specialized event in that case.", params: "0 100 1")]
	float m_fHealthPercent;

	override bool Apply(IEntity vehicle, out string reason)
	{
		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.GetDamageManager(vehicle);
		if (!damage || !damage.GetDefaultHitZone()) { reason = "Vehicle damage is not ready"; return false; }
		if (damage.IsDestroyed()) return true;
		HitZone zone = damage.GetDefaultHitZone();
		zone.SetHealth(zone.GetMaxHealth() * Math.Clamp(m_fHealthPercent * 0.01, 0, 1));
		return true;
	}
}
