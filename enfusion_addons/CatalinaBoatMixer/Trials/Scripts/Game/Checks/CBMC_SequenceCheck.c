//! Numerical model checks also run independently on each vessel in its free-drive world.
class CBMC_RoutePredictionCheck : CBMC_Check
{
	override protected float GetCalmSeconds() { return 2; }
	override protected void Begin() { CheckRoutePrediction(); Finish(); }

	protected CBM_BoatRouteState Forecast(float step, bool extended)
	{
		MP_VehiclePath path = new MP_VehiclePath();
		array<vector> points = {"0 0 0", "0 0 120", "150 0 120", "150 0 300"};
		if (extended) points.Insert("150 0 3000");
		path.SetPoints(points);
		foreach (vector point : points) path.m_aThrottles.Insert(0.5);
		CBM_BoatRouteState state = new CBM_BoatRouteState();
		if (m_Helm.CanPivot()) state.Heading = -Math.PI / 2;
		vector mins, maxs;
		m_Boat.GetBounds(mins, maxs);
		for (int i = 0; i < Math.Round(60 / step); i++)
		{
			float speed = Math.Sqrt(state.Surge * state.Surge + state.Sway * state.Sway);
			if (!CBM_BoatRouteDriver.Predict(path, m_Helm, state, step, Math.Max((maxs[2] - mins[2]) * 0.5, speed * 3), false)) break;
		}
		return state;
	}

	protected void CheckRoutePrediction()
	{
		CBM_BoatRouteState state = new CBM_BoatRouteState();
		m_Helm.AdvanceRoutePropulsion(state, 1, 60);
		state.Surge = m_Helm.GetAuthoredSpeed(1);
		float ahead = m_Helm.GetRouteStoppingDistance(state);
		Case("forecast_ignores_live_history", m_Helm.CBMC_CheckForecastHistory(state), "learned drag and live propeller state cannot leak into a forecast");
		state.Spin = -1;
		float astern = m_Helm.GetRouteStoppingDistance(state);
		Case("reversal_adds_stopping_distance", ahead > astern, string.Format("ahead=%1 astern=%2", ahead, astern));
		state.Spin = 1;
		m_Helm.AdvanceRoutePropulsion(state, -1, 0.05);
		Case("reversal_waits_for_propeller", state.Power == 0 && state.Spin > 0, "ahead rotation must decay before astern thrust");
		Case("assisted_coasting_yaw", m_Helm.CBMC_CheckCoastingYaw(), "zero propeller thrust must not suppress assisted yaw while moving");
		CBM_BoatRouteState coarse = Forecast(0.05, false);
		CBM_BoatRouteState fine = Forecast(0.025, false);
		float distance = vector.DistanceXZ(coarse.Position, fine.Position);
		float heading = Math.AbsFloat(coarse.Heading - fine.Heading) * Math.RAD2DEG;
		Case("forecast_step_convergence", coarse.Seconds > 59 && fine.Seconds > 59 && distance < 1 && heading < 1, string.Format("metres=%1 degrees=%2", distance, heading));
		CBM_BoatRouteState extended = Forecast(0.05, true);
		Case("route_extension_preserves_prefix", vector.DistanceXZ(coarse.Position, extended.Position) < 0.001 && Math.AbsFloat(coarse.Heading - extended.Heading) < 0.00001, "a distant endpoint cannot change integration of the existing approach");
	}

}

//! Focused regressions for sequence actions and route crossing.
class CBMC_SequenceCheck : CBMC_RoutePredictionCheck
{
	override protected float GetCalmSeconds() { return 2; }

	override protected bool FindBoat()
	{
		m_Boat = m_World.FindEntityByName("CBM_Boat");
		if (!m_Boat) return false;
		m_Helm = CBM_HelmComponent.Cast(m_Boat.FindComponent(CBM_HelmComponent));
		return m_Helm != null;
	}

	override protected void Begin()
	{
		IEntity owner = m_World.FindEntityByName("ArrivalSequence");
		if (!owner) { Fail("missing_sequence"); return; }
		MP_VehicleSequenceComponent sequence = MP_VehicleSequenceComponent.Cast(owner.FindComponent(MP_VehicleSequenceComponent));
		if (!sequence) { Fail("missing_sequence_component"); return; }
		MP_VehicleNavigationDriver driver = sequence.GetNavigation();
		Case("boat_navigation_owns_driver", CBM_BoatRouteDriver.Cast(driver) != null
			&& !owner.FindComponent(MP_VehicleNavigationComponent)
			&& driver == sequence.GetNavigation()
			&& driver == MP_VehicleSequenceComponent.FindNavigation(MP_VehicleSequenceComponent.FindVehicle(owner)),
			"one component owns the driver used by sequence and engine actions");
		Case("retry_preserves_event_order", sequence.GetExecution().CBMC_CheckRetryOrder(false), "");
		Case("expired_retry_releases_later_events", sequence.GetExecution().CBMC_CheckRetryOrder(true), "");
		Case("movement_owns_engine_events", sequence.GetExecution().CBMC_CheckEnginePriority(), "engine-on and engine-off movement both win");
		CheckRouteActions(owner);
		CheckBoatRouteOrders();
		CheckRecovery();
		CheckRoutePrediction();
		Finish();
	}

	protected void CheckBoatRouteOrders()
	{
		MP_VehiclePath path = new MP_VehiclePath();
		array<vector> points = {"0 0 0", "0 0 200", "0 0 500"};
		path.SetPoints(points);
		path.m_aThrottles = {1, 0.25, 0.25};
		path.m_fProgress = 195;
		CBM_BoatRouteState state = new CBM_BoatRouteState();
		state.Surge = m_Helm.GetAuthoredSpeed(1);
		Case("brakes_before_slower_leg", CBM_BoatRouteDriver.PlannedThrottle(path, m_Helm, state, 3) < 0, "incoming momentum is reduced before the lower cruise command");
		path.m_bClosed = true;
		path.m_fProgress = path.GetLength() + 250;
		Case("closed_route_wraps_throttle", path.ThrottleAtProgress() == 0.25, "power follows progress on a later lap");
		path.SetPoints({"0 0 0", "0 0 200", "200 0 200", "0 0 0"});
		path.m_bClosed = true;
		path.m_aThrottles = {1, 1, 1, 1};
		path.m_fProgress = path.GetLength() - 1;
		state.Surge = 0;
		CBM_BoatRouteDriver.DirectOrders(path, state, true, 25);
		Case("direct_closed_route_keeps_running", !path.m_bEnded && !path.m_bBraking, "Stop At End cannot stop a continuous route at its seam");
		path.SetPoints(points);
		path.m_fProgress = -1;
		path.m_aThrottles = {0.5, 0.5, 0.5};
		state.Position = "0 0 470";
		state.Surge = 20;
		state.LiveResponse = true;
		vector direct = CBM_BoatRouteDriver.DirectOrders(path, state, true, 10);
		Case("direct_keeps_literal_throttle_near_end", direct[0] == 0.5 && !path.m_bBraking && !path.m_bEnded, "speed and stopping distance cannot change Direct's throttle");
		state.Position = "0 0 495";
		direct = CBM_BoatRouteDriver.DirectOrders(path, state, true, 10);
		Case("direct_end_releases_inputs", direct == vector.Zero && path.m_bEnded && !path.m_bBraking && path.HasPassed(path.GetLength(), state.Position), "arrival releases controls and reaches the final waypoint event while the boat is still moving");
		path.m_bEnded = false;
		direct = CBM_BoatRouteDriver.DirectOrders(path, state, false, 10);
		Case("direct_runs_on_without_stop_at_end", direct[0] == 0.5 && !path.m_bEnded, "the caller can keep inputs active past the last waypoint");
		path.SetPoints(points);
		path.m_fProgress = -1;
		path.m_aThrottles = {0, 0, 0};
		state.Position = vector.Zero;
		state.Heading = -0.3;
		state.Surge = 2;
		state.LiveResponse = false;
		vector order = CBM_BoatRouteDriver.Orders(path, m_Helm, state, 30, false);
		Case("coasting_keeps_steering", order[0] == 0 && order[1] > 0, "a zero-power leg still steers while under way");
	}

	protected void CheckRecovery()
	{
		bool speed, braking, turn, fallback, forecast;
		m_Helm.CBMC_CheckLiveResponse(speed, braking, turn, fallback, forecast);
		Case("live_drag_reduces_cruise_target", speed, "increased measured drag lowers the available cruise target");
		Case("live_drag_changes_braking", braking, "measured resistance changes the stopping distance");
		Case("live_turn_response_reaches_steering", turn, "a wider measured turn increases the steering demand");
		Case("unmeasured_turn_uses_authored_response", fallback, "no turn measurements retain the authored estimate");
		Case("live_response_preserves_forecast", forecast, "live measurements cannot change the editor forecast");
		MP_VehiclePath path = new MP_VehiclePath();
		path.SetPoints({"100 0 0", "100 0 1000"});
		float tight = CBM_BoatRouteDriver.ChooseReturnDistance(path, vector.Zero, 0, 25);
		float wide = CBM_BoatRouteDriver.ChooseReturnDistance(path, vector.Zero, 0, 400);
		vector target = path.PointAt(wide);
		float distance = vector.DistanceXZ(vector.Zero, target);
		Case("return_allows_measured_turn_room", wide > tight && distance >= 800 * Math.Sin(Math.Atan2(target[0], target[2])), "weaker turning selects a farther intercept with room for its initial arc");
		float behind = CBM_BoatRouteDriver.ChooseReturnDistance(path, vector.Zero, Math.PI, 400);
		Case("return_attempts_when_no_forward_arc_fits", behind >= 0 && behind <= path.GetLength(), "an unfavorable heading still gets a best-effort target");
		CBM_BoatRouteDriver driver = new CBM_BoatRouteDriver();
		bool outage;
		bool status;
		driver.CBMC_CheckReturnStatus(m_Boat, outage, status);
		Case("return_outage_does_not_exhaust_progress_time", outage, "engine-off time keeps the return active");
		Case("return_status_reports_stop_and_pause", status, "return, no-progress braking, pause, player control, Direct and inactive states");
	}

	protected void CheckRouteActions(IEntity sequence)
	{
		MP_VehiclePath path = new MP_VehiclePath();
		array<vector> approach = {"0 0 100", "0 0 200"};
		path.SetPoints(approach);
		path.Join(vector.Zero);
		path.Advance(vector.Zero, 200);
		bool passed = !path.HasPassed(0, vector.Zero);
		path.Advance("0 0 99", 200);
		passed = passed && !path.HasPassed(0, "0 0 99");
		path.Advance("0 0 100", 200);
		passed = passed && path.HasPassed(0, "0 0 100") && !path.HasPassed(50, "0 0 100");
		path.Advance("0 0 151", 200);
		Case("route_start_waits_for_crossing", passed && path.HasPassed(0, "0 0 151") && path.HasPassed(50, "0 0 151"), "approach, exact start, and later crossing");

		MP_VehicleRouteEntity route = MP_VehicleRouteEntity.Cast(sequence);
		if (!route) { Case("waypoint_actions_keep_route_order", false, "sequence is not a route entity"); return; }
		while (route.GetChildren()) SCR_EntityHelper.DeleteEntityAndChildren(route.GetChildren());
		EntitySpawnParams params = new EntitySpawnParams();
		params.Parent = route;
		Resource prefab = Resource.Load("{C9E2D830A7F1456B}Prefabs/Authoring/MotorPool/MP_RouteWaypoint.et");
		array<vector> points = {};
		array<float> speeds = {};
		vector original = route.GetOrigin();
		route.SetOrigin(original + "25 10 -15");
		route.Update();
		params.Transform[3] = "0 0 100";
		MP_RouteWaypointEntity destination = MP_RouteWaypointEntity.Cast(GetGame().SpawnEntityPrefab(prefab, m_World, params));
		if (destination)
		{
			vector ship = MP_VehicleSequenceComponent.FindVehicle(sequence).GetOrigin();
			passed = route.Build(12, points, speeds).IsEmpty() && points.Count() == 2 && speeds.Count() == 2;
			if (passed) passed = vector.Distance(points[0], ship) < 0.001 && vector.DistanceXZ(points[1], destination.GetOrigin()) < 0.001 && Math.AbsFloat(points[1][1] - ship[1]) < 0.001;
			Case("route_starts_at_ship_with_one_destination", passed, "offset route origin and destination at a different height");
			SCR_EntityHelper.DeleteEntityAndChildren(destination);
		}
		else Case("route_starts_at_ship_with_one_destination", false, "waypoint spawn failed");
		route.SetOrigin(original);
		route.Update();
		// The later rounded corner revisits the start; a global nearest-point lookup selects distance zero.
		array<vector> positions = {"0 0 0", "50 0 0", "100 0 0", "100 0 100", "0 0 100", "0 0 0", "-100 0 0"};
		array<MP_RouteWaypointEntity> waypoints = {};
		foreach (int index, vector position : positions)
		{
			params.Transform[3] = position;
			MP_RouteWaypointEntity waypoint = MP_RouteWaypointEntity.Cast(GetGame().SpawnEntityPrefab(prefab, m_World, params));
			if (!waypoint) break;
			waypoint.m_iOrder = (index + 1) * 10;
			MP_VehicleSequenceAction action = new MP_VehicleSequenceAction();
			action.m_fStartTime = index;
			waypoint.m_aEvents = {action};
			waypoints.Insert(waypoint);
		}
		passed = waypoints.Count() == positions.Count() && route.Build(12, points, speeds).IsEmpty();
		string details = string.Format("waypoints=%1 points=%2 built=%3", waypoints.Count(), points.Count(), passed);
		if (passed) passed = path.SetPoints(points).IsEmpty() && points.Count() > positions.Count();
		path.m_fProgress = -1;
		if (passed)
		{
			array<ref MP_VehicleSequenceAction> actions = {};
			route.CollectActions(path, actions);
			float previous = -1;
			foreach (int index, MP_RouteWaypointEntity waypoint : waypoints)
			{
				MP_VehicleSequenceAction execution;
				foreach (MP_VehicleSequenceAction candidate : actions)
					if (candidate.m_fStartTime == index) execution = candidate;
				if (!execution) { passed = false; break; }
				float distance = execution.m_fRouteDistance;
				details += string.Format(" event%1=%2", index, distance);
				passed = passed && distance > previous;
				passed = passed && execution != waypoint.m_aEvents[0] && execution.m_TriggerPath == path;
				passed = passed && !waypoint.m_aEvents[0].m_TriggerPath && waypoint.m_aEvents[0].m_fRouteDistance == 0;
				if (index == 5) passed = passed && distance > 300;
				previous = distance;
			}
			passed = passed && actions.Count() == positions.Count();
		}
		Case("waypoint_actions_keep_route_order", passed, details);
		if (waypoints.Count() == positions.Count())
		{
			waypoints[0].m_fThrottlePercent = 50;
			waypoints[2].m_fThrottlePercent = 0;
			waypoints[4].m_fThrottlePercent = 25;
			array<float> throttles = {};
			passed = route.Build(12, points, speeds, null, throttles).IsEmpty();
			passed = passed && throttles.Count() == points.Count() && speeds.Count() == points.Count();
			if (passed)
			{
				float top = route.GetSequence().GetRouteTopSpeed();
				passed = top > 0 && throttles[waypoints[1].m_iPathPoint] == 0.5;
				passed = passed && throttles[waypoints[3].m_iPathPoint] == 0 && speeds[waypoints[3].m_iPathPoint] == 0;
				passed = passed && Math.AbsFloat(speeds[waypoints[4].m_iPathPoint] - m_Helm.GetAuthoredSpeed(0.25) * 3.6) < 0.001;
				path.SetPoints(points);
				path.m_aThrottles.Copy(throttles);
				path.m_fProgress = (path.m_aDistances[waypoints[2].m_iPathPoint] + path.m_aDistances[waypoints[3].m_iPathPoint]) * 0.5;
				passed = passed && path.ThrottleAtProgress() == 0;
			}
			Case("throttle_inheritance_and_zero", passed, "inherited throttle, explicit coasting, and tune-based speed samples");
		}
		foreach (MP_RouteWaypointEntity waypoint : waypoints) SCR_EntityHelper.DeleteEntityAndChildren(waypoint);
	}
}

modded class CBM_HelmComponent
{
	void CBMC_CheckLiveResponse(out bool speed, out bool braking, out bool turn, out bool fallback, out bool forecast)
	{
		float fit = m_fDragFit;
		float weight = m_fDragWeight;
		bool measured = m_bTurnMeasured;
		float ss = m_fTurnSS;
		float pss = m_fTurnPSS;
		float ppss = m_fTurnPPSS;
		float ks = m_fTurnKS;
		float kps = m_fTurnKPS;
		CBM_BoatRouteState state = new CBM_BoatRouteState();
		state.Surge = 2;
		state.Heading = -0.00001;
		MP_VehiclePath path = new MP_VehiclePath();
		path.SetPoints({"0 0 0", "0 0 10000"});
		path.m_aThrottles = {1, 1};
		vector authored = CBM_BoatRouteDriver.Orders(path, this, state, 30, false);
		float authoredSpeed = CBM_BoatRouteDriver.CruiseSpeed(this, state, 0.5);
		float authoredStop = CBM_BoatRouteDriver.StoppingDistance(this, state);
		state.LiveResponse = true;
		float liveSpeed = CBM_BoatRouteDriver.CruiseSpeed(this, state, 0.5);
		float liveStop = CBM_BoatRouteDriver.StoppingDistance(this, state);
		m_bTurnMeasured = false;
		float radius = CBM_BoatRouteDriver.TurnRadius(this, state, 2, 1);
		fallback = radius == GetEstimatedTurnRadius(7.2, 1);
		m_fDragFit = Math.Max(GetDrag(), 0.001) * 1000000000000.0;
		m_fDragWeight = 10000000000.0;
		m_bTurnMeasured = true;
		m_fTurnSS = 1;
		m_fTurnPSS = 0;
		m_fTurnPPSS = 0;
		m_fTurnKS = 1 / Math.Max(radius * 4, 1);
		m_fTurnKPS = 0;
		speed = CBM_BoatRouteDriver.CruiseSpeed(this, state, 0.5) < liveSpeed;
		braking = CBM_BoatRouteDriver.StoppingDistance(this, state) < liveStop;
		vector live = CBM_BoatRouteDriver.Orders(path, this, state, 30, false);
		turn = Math.AbsFloat(live[1]) > Math.AbsFloat(authored[1]);
		state.LiveResponse = false;
		forecast = CBM_BoatRouteDriver.Orders(path, this, state, 30, false) == authored;
		forecast = forecast && CBM_BoatRouteDriver.CruiseSpeed(this, state, 0.5) == authoredSpeed && CBM_BoatRouteDriver.StoppingDistance(this, state) == authoredStop;
		m_fDragFit = fit;
		m_fDragWeight = weight;
		m_bTurnMeasured = measured;
		m_fTurnSS = ss;
		m_fTurnPSS = pss;
		m_fTurnPPSS = ppss;
		m_fTurnKS = ks;
		m_fTurnKPS = kps;
	}

	bool CBMC_CheckCoastingYaw()
	{
		float handling = m_fHandling;
		float turn = m_fAssistedTurn;
		bool scaled = m_bScaledTurn;
		m_fHandling = 3;
		m_fAssistedTurn = 0.003;
		m_bScaledTurn = false;
		float rate = GetEstimatedTurnRate(7.2, 0, 1, 2, 0);
		m_fHandling = handling;
		m_fAssistedTurn = turn;
		m_bScaledTurn = scaled;
		return rate > 0;
	}

	bool CBMC_CheckForecastHistory(CBM_BoatRouteState state)
	{
		float before = GetRouteStoppingDistance(state);
		float fit = m_fDragFit;
		float weight = m_fDragWeight;
		float spin = m_fPushSpin;
		m_fDragFit = 1000000;
		m_fDragWeight = 1;
		m_fPushSpin = -1;
		float after = GetRouteStoppingDistance(state);
		m_fDragFit = fit;
		m_fDragWeight = weight;
		m_fPushSpin = spin;
		return before == after;
	}
}

modded class CBM_BoatRouteDriver
{
	void CBMC_CheckReturnStatus(IEntity boat, out bool outage, out bool status)
	{
		m_Owner = boat;
		m_Helm = CBM_HelmComponent.Find(boat);
		m_Controller = CarControllerComponent.Cast(boat.FindComponent(CarControllerComponent));
		bool engine = m_Controller.IsEngineOn();
		m_bDriving = true;
		m_State.Position = boat.GetOrigin();
		m_Path.SetPoints({m_State.Position + "100 0 0", m_State.Position + "100 0 1000"});
		PlanReturn();
		m_State.Surge = 2;
		status = GetRouteStatus() == CBM_EBoatRouteStatus.RETURNING;
		ReturnOrders(0.1, 30);
		// This synchronous fixture needs immediate engine state, without native stop/start delays.
		m_Controller.ForceStopEngine();
		ReturnOrders(61, 30);
		outage = !m_Controller.IsEngineOn() && GetRouteStatus() == CBM_EBoatRouteStatus.RETURNING;
		m_Controller.ForceStartEngine();
		vector order = ReturnOrders(61, 30);
		status = status && GetRouteStatus() == CBM_EBoatRouteStatus.STOPPING_NO_PROGRESS && order[0] < 0;
		m_State.Surge = 0;
		ReturnOrders(0.1, 30);
		status = status && GetRouteStatus() == CBM_EBoatRouteStatus.PAUSED_NO_PROGRESS && IsRoutePaused();
		m_bHelmTaken = true;
		status = status && GetRouteStatus() == CBM_EBoatRouteStatus.PLAYER_CONTROL;
		m_bHelmTaken = false;
		m_bDirect = true;
		status = status && GetRouteStatus() == CBM_EBoatRouteStatus.FOLLOWING;
		m_bDriving = false;
		status = status && GetRouteStatus() == CBM_EBoatRouteStatus.INACTIVE;
		if (!engine) m_Controller.ForceStopEngine();
	}
}

//! Fail an action once (or through its retry deadline) without relying on engine startup luck.
class CBMC_PendingSequenceAction : MP_VehicleSequenceAction
{
	ref array<int> Applied;
	int Value;
	int Retries;

	override bool Apply(IEntity vehicle, out string reason)
	{
		if (Retries > 0) { Retries--; reason = "sequence regression readiness gate"; return false; }
		Applied.Insert(Value);
		return true;
	}
}

modded class MP_VehicleSequence
{
	bool CBMC_CheckRetryOrder(bool expires)
	{
		ref array<ref MP_VehicleSequenceAction> authored = m_aActions;
		ref array<int> applied = {};
		CBMC_PendingSequenceAction first = new CBMC_PendingSequenceAction();
		first.Applied = applied;
		first.Retries = 1;
		if (expires) first.Retries = 10;
		CBMC_PendingSequenceAction second = new CBMC_PendingSequenceAction();
		second.Applied = applied;
		second.Value = 1;
		second.m_fStartTime = 1;
		CBMC_PendingSequenceAction third = new CBMC_PendingSequenceAction();
		third.Applied = applied;
		third.Value = 2;
		third.m_fStartTime = 1;
		// Time sorting must place first ahead of the authored equal-time pair.
		m_aActions = {second, first, third};
		ApplyActions(1, false);
		bool passed = applied.IsEmpty() && m_aActions.Count() == 3;
		if (expires) ApplyActions(6, false);
		else ApplyActions(2, false);
		if (expires) passed = passed && applied.Count() == 2 && applied[0] == 1 && applied[1] == 2;
		else passed = passed && applied.Count() == 3 && applied[0] == 0 && applied[1] == 1 && applied[2] == 2;
		passed = passed && m_aActions.IsEmpty();
		m_aActions = authored;
		return passed;
	}

	bool CBMC_CheckEnginePriority()
	{
		ref array<ref MP_VehicleSequenceAction> authored = m_aActions;
		CarControllerComponent controller = CarControllerComponent.Cast(m_Vehicle.FindComponent(CarControllerComponent));
		bool original = controller.IsEngineOn();
		bool passed = true;
		for (int state = 0; state < 2; state++)
		{
			bool running = state == 1;
			passed = m_Navigation.SetEngineRunning(running) && passed;
			MP_EngineRule action = new MP_EngineRule();
			action.m_bEngineRunning = !running;
			m_aActions = {action};
			ApplyActions(0, true);
			passed = passed && controller.IsEngineOn() == running && m_aActions.IsEmpty();
		}
		m_Navigation.SetEngineRunning(original);
		m_aActions = authored;
		return passed;
	}
}
