enum CBM_EBoatNavigation
{
	CBM,
	DIRECT
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Boat Navigation: parent this prefab to the target ship. Edit navigation and all timed actions here; move its waypoint and event-marker children in the world.")]
class CBM_BoatNavigationComponentClass : MP_VehicleSequenceComponentClass {}

class CBM_BoatNavigationComponent : MP_VehicleSequenceComponent
{
	[Attribute("0", UIWidgets.ComboBox, "CBM follows and recovers the route using the vessel's measured response. Direct aims at waypoints with literal throttle. Neither mode checks obstacles or water depth.", "", ParamEnumArray.FromEnum(CBM_EBoatNavigation), category: "Navigation")]
	protected CBM_EBoatNavigation m_eNavigation;
	[Attribute("1", UIWidgets.CheckBox, "Follow the contained route. Disable for timer-only behavior; timed actions still run.", category: "Navigation")]
	protected bool m_bNavigate;
	[Attribute("0", UIWidgets.EditBox, "Seconds after sequence start before departure.", "0 inf 0.1", category: "Navigation")]
	protected float m_fDepartureTime;
	[Attribute("100", UIWidgets.Slider, "Direct applies this throttle literally. CBM estimates cruise speed from this throttle and the vessel tune. Waypoints override their outgoing leg. CBM adjusts power toward that speed, brakes for lower speeds and uses differential pod thrust through tight turns. Zero coasts; 100 is full ahead.", "0 100 1", category: "Navigation")]
	protected float m_fDefaultThrottlePercent;
	[Attribute("1", UIWidgets.CheckBox, "End navigation at the final waypoint of an open route. CBM brakes before arrival; Direct releases its inputs on reaching the waypoint and coasts.", category: "Navigation")]
	protected bool m_bStopAtEnd;
	[Attribute("0", UIWidgets.CheckBox, "Close the route back to the ship's authored starting position and repeat continuously. Stop At End does not end a looping route. Helm handoffs preserve the route and sequence timers.", category: "Navigation")]
	protected bool m_bLoopRoute;
	[Attribute("0", UIWidgets.EditBox, "Seconds after sequence start to cancel navigation. Zero disables the cutoff. Timed actions continue.", "0 inf 0.1", category: "Navigation")]
	protected float m_fStopTime;
	[Attribute("1", UIWidgets.CheckBox, "Restart a failed engine once it is repaired or no longer flooded, then continue navigating. Disabled, an engine failure cancels the sequence.", category: "Navigation")]
	protected bool m_bRestartEngine;
	[Attribute("0", UIWidgets.CheckBox, "Start with selected anchors deployed. Works with navigation disabled.", category: "Anchors")]
	protected bool m_bStartAnchorsDeployed;
	[Attribute("", UIWidgets.EditBox, "Boat-local anchor IDs. Empty selects all anchors on this ship.", category: "Anchors")]
	protected ref array<string> m_aSpawnAnchorIds;
	[Attribute("12", UIWidgets.EditBox, "Minimum planned turning radius in metres.", "1 500 0.1", category: "Navigation")]
	protected float m_fTurnRadius;
	[Attribute("3", UIWidgets.EditBox, "Seconds ahead to steer, with a minimum of half the hull length.", "0.5 10 0.1", category: "Navigation")]
	protected float m_fLookAhead;
	[Attribute("0", UIWidgets.EditBox, "Random variation in scripted controls and supplied course points, percent.", "0 50 1", category: "Navigation")]
	protected float m_fVariation;

	override bool OwnsNavigation() { return true; }
	override bool ValidateVehicle(Resource vehicle, bool wheeledDrive, bool hasNavigation, out string reason)
	{
		if (!m_bNavigate && (!m_aRules || m_aRules.IsEmpty())) return true;
		return CanSteerVehicle(vehicle, wheeledDrive, reason);
	}

	static bool CanSteerVehicle(Resource vehicle, bool wheeledDrive, out string reason)
	{
		if (wheeledDrive && SCR_BaseContainerTools.FindComponentSource(vehicle, CBM_HelmComponent)) return true;
		reason = "water navigation needs a helm, car controller and wheeled simulation";
		return false;
	}
	override bool RestartsEngine() { return m_bRestartEngine; }

	override MP_VehicleNavigationDriver CreateNavigation(IEntity vehicle)
	{
		CBM_BoatRouteDriver navigation = new CBM_BoatRouteDriver();
		navigation.m_Owner = vehicle;
		navigation.m_fTurnRadius = m_fTurnRadius;
		navigation.m_fLookAhead = m_fLookAhead;
		navigation.m_fVariation = m_fVariation;
		navigation.m_bDirect = m_eNavigation == CBM_EBoatNavigation.DIRECT;
		return navigation;
	}

	MP_VehicleSequence StartDirectMove(IEntity vehicle, vector destination)
	{
		MP_PathRule route = new MP_PathRule();
		route.m_fSpeed = GetRouteSpeed(vehicle);
		if (!route.m_Path.SetPoints({vehicle.GetOrigin(), destination}).IsEmpty()) return null;
		route.m_Path.m_fSpeed = route.m_fSpeed;
		route.m_Path.m_aThrottles = {GetRouteThrottle(), GetRouteThrottle()};
		MP_VehicleSequence run = Start(vehicle, route);
		if (run) CBM_BoatRouteDriver.Cast(run.GetNavigation()).m_bDirect = true;
		return run;
	}

	override protected void PrepareRules(notnull array<ref MP_VehicleSequenceRule> rules, IEntity vehicle)
	{
		if (!m_bNavigate) return;
		MP_PathRule route = new MP_PathRule();
		route.m_fStartTime = m_fDepartureTime;
		route.m_fStopTime = m_fStopTime;
		route.m_fSpeed = GetRouteSpeed(vehicle);
		route.m_bStopAtEnd = m_bStopAtEnd;
		rules.InsertAt(route, 0);
	}

	override protected void CollectActions(notnull array<ref MP_VehicleSequenceAction> actions)
	{
		if (!m_bStartAnchorsDeployed) return;
		CBM_LowerAnchorRule anchors = new CBM_LowerAnchorRule();
		anchors.m_aAnchorIds = m_aSpawnAnchorIds;
		anchors.m_bImmediate = true;
		actions.Insert(anchors);
	}

	override float GetRouteThrottle()
	{
		float throttle = m_fDefaultThrottlePercent;
#ifdef WORKBENCH
		BaseContainer source = GetEditorSource();
		if (source) source.Get("m_fDefaultThrottlePercent", throttle);
#endif
		return Math.Clamp(throttle, 0, 100) * 0.01;
	}

	override float GetRouteTopSpeed()
	{
		IEntity boat = FindVehicle(GetOwner());
		if (!boat) return 0;
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(boat.FindComponent(CBM_HelmComponent));
		if (!helm) return 0;
		return helm.GetAuthoredTopSpeed() * 3.6;
	}

	override float GetRouteSpeedForThrottle(float throttle, IEntity vehicle = null)
	{
		if (!vehicle) vehicle = GetOwner();
		CBM_HelmComponent helm = CBM_HelmComponent.Find(vehicle);
		if (!helm) return 0;
		return helm.GetAuthoredSpeed(throttle) * 3.6;
	}

	override float GetRouteSpeed(IEntity vehicle = null) { return GetRouteSpeedForThrottle(GetRouteThrottle(), vehicle); }

	override bool IsRouteLooped()
	{
		bool loop = m_bLoopRoute;
#ifdef WORKBENCH
		BaseContainer source = GetEditorSource();
		if (source) source.Get("m_bLoopRoute", loop);
#endif
		return loop;
	}

	override float GetRouteTurnRadius(float speedKmh, IEntity vehicle = null)
	{
		if (m_eNavigation == CBM_EBoatNavigation.DIRECT) return 0;
		float radius = m_fTurnRadius;
		float lookAhead = m_fLookAhead;
#ifdef WORKBENCH
		BaseContainer source = GetEditorSource();
		if (source)
		{
			source.Get("m_fTurnRadius", radius);
			source.Get("m_fLookAhead", lookAhead);
		}
#endif
		if (!vehicle) vehicle = GetOwner();
		CBM_HelmComponent helm = CBM_HelmComponent.Find(vehicle);
		if (helm && speedKmh > 0) radius = Math.Max(radius, helm.GetAuthoredTurnRadius(speedKmh));
		return Math.Max(radius, speedKmh / 3.6 * lookAhead);
	}

#ifdef WORKBENCH
	protected bool m_bPreviewRefresh;
	protected CBM_HelmComponent m_PreviewHelm;
	protected BaseContainer m_PreviewSource;
	protected float m_fPreviewLookAhead;
	protected float m_fPreviewHalfLength;
	protected bool m_bPreviewStopAtEnd;

	// Pending editor values stay fixed during one synchronous refresh, including its change check.
	override void BeginRoutePreview()
	{
		m_PreviewSource = GetEditorSource();
		m_fPreviewLookAhead = m_fLookAhead;
		m_bPreviewStopAtEnd = m_bStopAtEnd;
		if (m_PreviewSource)
		{
			m_PreviewSource.Get("m_fLookAhead", m_fPreviewLookAhead);
			m_PreviewSource.Get("m_bStopAtEnd", m_bPreviewStopAtEnd);
		}
		IEntity boat = FindVehicle(GetOwner());
		vector mins, maxs;
		if (boat) boat.GetBounds(mins, maxs);
		m_fPreviewHalfLength = (maxs[2] - mins[2]) * CBM_BoatRouteDriver.LOOK_AHEAD_LENGTHS;
		m_PreviewHelm = CBM_HelmComponent.Find(GetOwner());
		if (m_PreviewHelm)
		{
			m_PreviewHelm.GetAuthoredDynamics();
			m_PreviewHelm.m_bPredictingRoute = true;
		}
		m_bPreviewRefresh = true;
	}

	override void EndRoutePreview()
	{
		if (m_PreviewHelm) m_PreviewHelm.m_bPredictingRoute = false;
		m_PreviewHelm = null;
		m_PreviewSource = null;
		m_bPreviewRefresh = false;
	}

	override MP_VehicleRouteState CreateRoutePreviewState() { return new CBM_BoatRouteState(); }

	override void AddRoutePreviewInputs(array<vector> inputs)
	{
		CBM_HelmComponent helm = CBM_HelmComponent.Find(GetOwner());
		if (helm) helm.AddRoutePreviewInputs(inputs);
	}

	protected bool HasUnmodelledActions(BaseContainer source)
	{
		if (!source) return false;
		BaseContainerList events = source.GetObjectArray("m_aEvents");
		for (int i = 0; events && i < events.Count(); i++)
		{
			string action = events.Get(i).GetClassName();
			// Navigation owns the engine; horns do not change its course model.
			if (action != "MP_EngineRule" && action != "CBM_HornRule") return true;
		}
		return false;
	}

	override string GetRoutePreviewProblem()
	{
		if (m_eNavigation == CBM_EBoatNavigation.DIRECT) return "Direct: aim at each waypoint at fixed throttle";
		BaseContainer source = GetEditorSource();
		bool anchors = m_bStartAnchorsDeployed;
		float variation = m_fVariation;
		if (source)
		{
			source.Get("m_bStartAnchorsDeployed", anchors);
			source.Get("m_fVariation", variation);
			BaseContainerList rules = source.GetObjectArray("m_aRules");
			if (rules && rules.Count() > 0) return "Course prediction unavailable: movement overrides";
		}
		if (anchors) return "Course prediction unavailable: anchors start deployed";
		if (variation > 0) return "Course prediction unavailable: random navigation variation";
		if (HasUnmodelledActions(source)) return "Course prediction unavailable: actions can change vessel motion";
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		for (IEntity child = GetOwner().GetChildren(); child; child = child.GetSibling())
		{
			if (MP_RouteMarkerEntity.Cast(child) && HasUnmodelledActions(editor.GetApi().EntityToSource(child)))
				return "Course prediction unavailable: route actions can change vessel motion";
		}
		return string.Empty;
	}

	override bool AdvanceRoutePreview(MP_VehiclePath path, MP_VehicleRouteState state, float seconds)
	{
		CBM_HelmComponent helm = m_PreviewHelm;
		if (!helm) helm = CBM_HelmComponent.Find(GetOwner());
		CBM_BoatRouteState boatState = CBM_BoatRouteState.Cast(state);
		if (!helm || !boatState) return false;
		float speed = Math.Sqrt(state.Surge * state.Surge + state.Sway * state.Sway) * 3.6;
		bool predicting = helm.m_bPredictingRoute;
		helm.m_bPredictingRoute = true;
		bool moving = CBM_BoatRouteDriver.Predict(path, helm, boatState, seconds, GetRoutePreviewLookAhead(speed, path.ThrottleAtProgress()), GetRoutePreviewStopsAtEnd());
		helm.m_bPredictingRoute = predicting;
		return moving;
	}

	override float GetRoutePreviewTurnRadius(float speedKmh, float throttle = 1)
	{
		IEntity boat = FindVehicle(GetOwner());
		CBM_HelmComponent helm;
		if (boat) helm = CBM_HelmComponent.Cast(boat.FindComponent(CBM_HelmComponent));
		float radius;
		if (helm) radius = helm.GetEstimatedTurnRadius(speedKmh, throttle);
		if (radius <= 0) return GetRouteTurnRadius(speedKmh);
		return radius;
	}

	override bool CanRoutePreviewPivot(float speedKmh, float headingError)
	{
		if (speedKmh / 3.6 >= CBM_HelmComponent.TURN_MIN_SPEED || Math.AbsFloat(headingError) * Math.RAD2DEG <= CBM_BoatRouteDriver.PIVOT_ANGLE) return false;
		IEntity boat = FindVehicle(GetOwner());
		if (!boat) return false;
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(boat.FindComponent(CBM_HelmComponent));
		return helm && helm.CanPivot();
	}

	override vector GetRoutePreviewDynamics(float throttle)
	{
		IEntity boat = FindVehicle(GetOwner());
		if (!boat) return vector.Zero;
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(boat.FindComponent(CBM_HelmComponent));
		if (!helm) return vector.Zero;
		return helm.GetAuthoredPreviewDynamics(throttle);
	}

	override bool GetRoutePreviewTiming(out float departure, out float cutoff, out bool rough)
	{
		departure = m_fDepartureTime;
		cutoff = m_fStopTime;
		rough = false;
		BaseContainer source = GetEditorSource();
		if (source)
		{
			source.Get("m_fDepartureTime", departure);
			source.Get("m_fStopTime", cutoff);
			BaseContainerList rules = source.GetObjectArray("m_aRules");
			if (rules && rules.Count() > 0) rough = true;
		}
		else if (m_aRules && m_aRules.Count() > 0) rough = true;
		return true;
	}

	override bool GetRoutePreviewStopsAtEnd()
	{
		if (m_bPreviewRefresh) return m_bPreviewStopAtEnd;
		bool stop = m_bStopAtEnd;
		BaseContainer source = GetEditorSource();
		if (source) source.Get("m_bStopAtEnd", stop);
		return stop;
	}

	override float GetRoutePreviewLookAhead(float speedKmh, float throttle)
	{
		if (m_bPreviewRefresh) return Math.Max(1, Math.Max(m_fPreviewHalfLength, speedKmh / 3.6 * m_fPreviewLookAhead));
		float seconds = m_fLookAhead;
		BaseContainer source = GetEditorSource();
		if (source) source.Get("m_fLookAhead", seconds);
		IEntity boat = FindVehicle(GetOwner());
		vector mins, maxs;
		if (boat) boat.GetBounds(mins, maxs);
		return Math.Max(1, Math.Max((maxs[2] - mins[2]) * CBM_BoatRouteDriver.LOOK_AHEAD_LENGTHS, speedKmh / 3.6 * seconds));
	}

	// Read the pending editor values before Workbench recreates this component.
	protected BaseContainer GetEditorSource()
	{
		if (m_bPreviewRefresh) return m_PreviewSource;
		if (!SCR_Global.IsEditMode()) return null;
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		IEntitySource source = editor.GetApi().EntityToSource(GetOwner());
		for (int i = 0; source && i < source.GetComponentCount(); i++)
			if (source.GetComponent(i).GetClassName() == "CBM_BoatNavigationComponent") return source.GetComponent(i);
		return null;
	}

	override bool IsRoutePreviewEnabled() { return m_bNavigate; }

	override bool _WB_OnKeyChanged(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent)
	{
		MP_VehicleRouteEntity route = MP_VehicleRouteEntity.Cast(owner);
		if (route) route.FitEventMarkers();
		return false;
	}
#endif
}
