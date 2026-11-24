[EntityEditorProps(category: "MotorPool/Navigation", description: "Route starts at the vehicle and follows ordered waypoint entities. Move waypoints to reshape it; event markers slide along the resulting course.", color: "60 220 255 255", style: "box", dynamicBox: true)]
class MP_VehicleRouteEntityClass : GenericEntityClass {}

class MP_VehicleRouteEntity : GenericEntity
{
	MP_VehicleSequenceComponent GetSequence()
	{
		return MP_VehicleSequenceComponent.Cast(FindComponent(MP_VehicleSequenceComponent));
	}

	vector GetStartPosition()
	{
		IEntity vehicle = MP_VehicleSequenceComponent.FindVehicle(this);
		if (vehicle) return vehicle.GetOrigin();
		return GetOrigin();
	}

	vector ConstrainPosition(vector position)
	{
		vector start = GetStartPosition();
		position[1] = start[1];
		return position;
	}

	void GetWaypoints(notnull array<MP_RouteWaypointEntity> waypoints, MP_RouteWaypointEntity excluded = null)
	{
		for (IEntity child = GetChildren(); child; child = child.GetSibling())
		{
			MP_RouteWaypointEntity point = MP_RouteWaypointEntity.Cast(child);
			if (!point || point == excluded) continue;
			int index = waypoints.Count();
			while (index > 0 && waypoints[index - 1].GetOrder() > point.GetOrder()) index--;
			waypoints.InsertAt(point, index);
		}
	}

	protected vector WaypointPosition(MP_RouteWaypointEntity point)
	{
		vector position = point.GetOrigin();
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
		{
			IEntitySource source = _WB_GetEditorAPI().EntityToSource(point);
			vector local;
			if (source && source.Get("coords", local)) position = CoordToParent(local);
		}
#endif
		return ConstrainPosition(position);
	}

	//! The same sampled course drives the boat and supplies the editor preview.
	string Build(float defaultSpeed, notnull array<vector> points, notnull array<float> speeds, MP_RouteWaypointEntity excluded = null, array<float> throttles = null, map<MP_RouteWaypointEntity, string> problems = null, IEntity vehicle = null)
	{
		if (problems) problems.Clear();
		points.Clear();
		speeds.Clear();
		array<float> throttleSamples = throttles;
		if (!throttleSamples) throttleSamples = {};
		throttleSamples.Clear();
		array<MP_RouteWaypointEntity> waypoints = {};
		GetWaypoints(waypoints, excluded);
		MP_VehicleSequenceComponent sequence = GetSequence();
		int count = waypoints.Count();
		if (count == 0) return "Add a destination waypoint";
		array<vector> positions = {};
		array<float> legSpeeds = {};
		array<float> legThrottles = {};
		float throttle = 1;
		if (sequence)
		{
			throttle = sequence.GetRouteThrottle();
		}
		float defaultThrottle = throttle;
		float speed = defaultSpeed;
		foreach (MP_RouteWaypointEntity waypoint : waypoints)
		{
			positions.Insert(WaypointPosition(waypoint));
			if (waypoint.GetThrottlePercent() >= 0)
			{
				throttle = Math.Clamp(waypoint.GetThrottlePercent(), 0, 100) * 0.01;
				if (sequence) speed = sequence.GetRouteSpeedForThrottle(throttle, vehicle);
				else speed = defaultSpeed * throttle;
			}
			legSpeeds.Insert(speed);
			legThrottles.Insert(throttle);
		}
		vector routeStart = GetStartPosition();
		bool firstAtStart = vector.DistanceXZ(routeStart, positions[0]) < 0.1;
		if (count == 1 && firstAtStart)
		{
			if (problems) problems.Set(waypoints[0], "Move the destination away from the vehicle");
			return "Move the destination away from the vehicle";
		}
		if (firstAtStart) positions[0] = routeStart;
		// Keep an authored start marker usable without adding a zero-length first leg.
		if (!firstAtStart)
		{
			points.Insert(routeStart);
			speeds.Insert(defaultSpeed);
			throttleSamples.Insert(defaultThrottle);
		}
		for (int i = 0; i < count; i++)
		{
			vector position = positions[i];
			waypoints[i].m_iPathPoint = points.Count();
			if ((i == 0 && firstAtStart) || i == count - 1)
			{
				points.Insert(position);
				speeds.Insert(legSpeeds[i]);
				throttleSamples.Insert(legThrottles[i]);
				continue;
			}
			int previous = i - 1;
			int next = i + 1;
			vector incoming = position - routeStart;
			float incomingSpeed = defaultSpeed;
			float incomingThrottle = defaultThrottle;
			if (i > 0)
			{
				incoming = position - positions[previous];
				incomingSpeed = legSpeeds[previous];
				incomingThrottle = legThrottles[previous];
			}
			vector outgoing = positions[next] - position;
			float available = Math.Min(incoming.Length(), outgoing.Length()) * 0.45;
			if (available < 0.1)
			{
				if (problems) problems.Set(waypoints[i], "Separate overlapping waypoints");
				return "Separate overlapping waypoints";
			}
			incoming.Normalize();
			outgoing.Normalize();
			float angle = Math.Acos(Math.Clamp(vector.Dot(incoming, outgoing), -1, 1));
			float radius;
			if (sequence) radius = Math.Max(sequence.GetRouteTurnRadius(incomingSpeed, vehicle), sequence.GetRouteTurnRadius(legSpeeds[i], vehicle));
			if (angle < 0.01 || radius <= 0)
			{
				points.Insert(position);
				speeds.Insert(legSpeeds[i]);
				throttleSamples.Insert(legThrottles[i]);
				continue;
			}
			float tangent = radius * Math.Tan(angle * 0.5);
			if (angle > Math.PI - 0.05 || tangent > available)
			{
				// Keep the requested corner; steering may miss it instead of rejecting navigation.
				points.Insert(position);
				speeds.Insert(legSpeeds[i]);
				throttleSamples.Insert(legThrottles[i]);
				continue;
			}
			float side = 1;
			if (incoming[2] * outgoing[0] - incoming[0] * outgoing[2] < 0) side = -1;
			vector entry = position - incoming * tangent;
			vector centre = entry + Vector(incoming[2], 0, -incoming[0]) * radius * side;
			float start = Math.Atan2(entry[0] - centre[0], entry[2] - centre[2]);
			int steps = Math.Clamp(Math.Ceil(angle * radius / 2), 4, 256);
			waypoints[i].m_iPathPoint += steps / 2;
			for (int step = 0; step <= steps; step++)
			{
				float turn = start + side * angle * step / steps;
				points.Insert(centre + Vector(Math.Sin(turn), 0, Math.Cos(turn)) * radius);
				if (step < steps / 2)
				{
					speeds.Insert(incomingSpeed);
					throttleSamples.Insert(incomingThrottle);
				}
				else
				{
					speeds.Insert(legSpeeds[i]);
					throttleSamples.Insert(legThrottles[i]);
				}
			}
		}
		if (sequence && sequence.IsRouteLooped())
		{
			if (points.Count() < 3) return "A looping route needs at least three distinct points";
			if (vector.DistanceXZ(points[points.Count() - 1], points[0]) > 0.1)
			{
				points.Insert(points[0]);
				speeds.Insert(speeds[0]);
				throttleSamples.Insert(throttleSamples[0]);
			}
		}
		return string.Empty;
	}

	MP_VehiclePath Preview(MP_RouteWaypointEntity excluded = null)
	{
		MP_VehicleSequenceComponent sequence = GetSequence();
		float speed = 20;
		if (sequence) speed = sequence.GetRouteSpeed();
		array<vector> points = {};
		array<float> speeds = {};
		Build(speed, points, speeds, excluded);
		if (points.Count() < 2) return null;
		MP_VehiclePath path = new MP_VehiclePath();
		if (!path.SetPoints(points).IsEmpty()) return null;
		path.m_bClosed = sequence && sequence.IsRouteLooped();
		return path;
	}

	void CollectActions(MP_VehiclePath path, notnull array<ref MP_VehicleSequenceAction> actions)
	{
		for (IEntity child = GetChildren(); child; child = child.GetSibling())
		{
			MP_RouteMarkerEntity marker = MP_RouteMarkerEntity.Cast(child);
			if (!marker || !marker.m_aEvents) continue;
			float distance;
			MP_RouteWaypointEntity waypoint = MP_RouteWaypointEntity.Cast(marker);
			if (waypoint) distance = path.m_aDistances[waypoint.m_iPathPoint];
			MP_RouteEventEntity eventMarker = MP_RouteEventEntity.Cast(marker);
			if (eventMarker) distance = Math.Clamp(eventMarker.m_fDistance, 0, path.GetLength());
			if (distance < path.m_fProgress) continue;
			foreach (MP_VehicleSequenceAction authored : marker.m_aEvents)
			{
				if (!authored) continue;
				MP_VehicleSequenceAction action = MP_VehicleSequenceAction.Cast(MP_VehicleSequenceComponent.CopyAuthored(authored));
				if (!action) continue;
				action.m_TriggerPath = path;
				action.m_fRouteDistance = distance;
				actions.Insert(action);
			}
		}
	}

#ifdef WORKBENCH
	bool m_bFittingMarkers;
	protected ref array<vector> m_aPreviewInputs = {};
	protected ref array<MP_RouteWaypointEntity> m_aPreviewWaypoints = {};
	protected ref array<ref Shape> m_aPreviewShapes = {};
	protected ref array<float> m_aPreviewTimes = {};
	protected ref array<vector> m_aPreviewCourse = {};
	protected ref array<float> m_aPreviewSeconds = {};
	protected string m_sPreviewProblem;
	protected vector m_vPreviewProblemPosition;
	protected string m_sPreviewStartLabel;
	protected string m_sPreviewSequenceProblem;
	static const float PREVIEW_STEP_SECONDS = 0.05;

	// Compare effective inputs, including pending editor values and recreated waypoint entities.
	protected bool PreviewInputsChanged(MP_VehicleSequenceComponent sequence)
	{
		array<vector> inputs = {GetStartPosition()};
		IEntity vehicle = MP_VehicleSequenceComponent.FindVehicle(this);
		if (vehicle)
		{
			vector transform[4];
			vehicle.GetWorldTransform(transform);
			inputs.Insert(transform[2]);
		}
		float speed = 20;
		float topSpeed = 20;
		float throttle = 1;
		if (sequence)
		{
			string sequenceProblem = sequence.GetRoutePreviewProblem();
			if (sequenceProblem != m_sPreviewSequenceProblem) m_aPreviewInputs.Clear();
			m_sPreviewSequenceProblem = sequenceProblem;
			speed = sequence.GetRouteSpeed();
			topSpeed = sequence.GetRouteTopSpeed();
			sequence.AddRoutePreviewInputs(inputs);
			throttle = sequence.GetRouteThrottle();
			float departure, cutoff;
			bool rough;
			bool timed = sequence.GetRoutePreviewTiming(departure, cutoff, rough);
			inputs.Insert(Vector(departure, cutoff, rough));
			inputs.Insert(Vector(timed, sequence.GetRoutePreviewStopsAtEnd(), sequence.IsRouteLooped()));
			inputs.Insert(Vector(sequence.GetRouteTurnRadius(speed), sequence.GetRoutePreviewLookAhead(speed, throttle), 0));
			inputs.Insert(sequence.GetRoutePreviewDynamics(throttle));
			inputs.Insert(Vector(sequence.GetRoutePreviewTurnRadius(0), sequence.GetRoutePreviewTurnRadius(speed), sequence.CanRoutePreviewPivot(0, Math.PI)));
		}
		inputs.Insert(Vector(speed, topSpeed, throttle));
		array<MP_RouteWaypointEntity> waypoints = {};
		GetWaypoints(waypoints);
		bool changed = waypoints.Count() != m_aPreviewWaypoints.Count();
		foreach (int index, MP_RouteWaypointEntity waypoint : waypoints)
		{
			if (!changed && waypoint != m_aPreviewWaypoints[index]) changed = true;
			inputs.Insert(WaypointPosition(waypoint));
			float percent = waypoint.GetThrottlePercent();
			inputs.Insert(Vector(waypoint.GetOrder(), percent, 0));
			if (percent >= 0)
			{
				throttle = Math.Clamp(percent, 0, 100) * 0.01;
				if (sequence) speed = sequence.GetRouteSpeedForThrottle(throttle, vehicle);
				else speed = topSpeed * throttle;
			}
			if (sequence)
			{
				inputs.Insert(Vector(sequence.GetRouteTurnRadius(speed), sequence.GetRoutePreviewLookAhead(speed, throttle), 0));
				inputs.Insert(sequence.GetRoutePreviewDynamics(throttle));
				inputs.Insert(Vector(sequence.GetRoutePreviewTurnRadius(speed, throttle), 0, 0));
			}
		}
		if (inputs.Count() != m_aPreviewInputs.Count()) changed = true;
		for (int i = 0; !changed && i < inputs.Count(); i++)
			if (inputs[i] != m_aPreviewInputs[i]) changed = true;
		if (!changed) return false;
		m_aPreviewInputs.Copy(inputs);
		m_aPreviewWaypoints.Copy(waypoints);
		return true;
	}

	void PreservePositionsOnShipTransform(vector previousAngles, vector angles, vector displacement)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (m_bFittingMarkers || api.UndoOrRedoIsRestoring() || !api.IsDoingEditAction()) return;
		IEntitySource route = api.EntityToSource(this);
		vector routeAngles, routePosition;
		float scale = 1;
		route.Get("angles", routeAngles);
		route.Get("coords", routePosition);
		route.Get("scale", scale);
		if (scale <= 0) return;
		vector previousRotation[3], rotation[3], routeRotation[3];
		Math3D.AnglesToMatrix(Vector(previousAngles[1], previousAngles[0], previousAngles[2]), previousRotation);
		Math3D.AnglesToMatrix(Vector(angles[1], angles[0], angles[2]), rotation);
		Math3D.AnglesToMatrix(Vector(routeAngles[1], routeAngles[0], routeAngles[2]), routeRotation);
		array<IEntitySource> markers = {};
		array<vector> positions = {};
		for (int i = 0; i < route.GetNumChildren(); i++)
		{
			IEntitySource marker = route.GetChild(i);
			if (!marker.GetClassName().ToType().IsInherited(MP_RouteMarkerEntity)) continue;
			vector local;
			marker.Get("coords", local);
			vector shipLocal = local.Multiply3(routeRotation) * scale + routePosition;
			shipLocal = (shipLocal.Multiply3(previousRotation) + displacement).InvMultiply3(rotation);
			vector corrected = (shipLocal - routePosition).InvMultiply3(routeRotation) / scale;
			markers.Insert(marker);
			positions.Insert(corrected);
		}
		// Capture sources before edits recreate marker entities; keep corrections in the ship's undo action.
		m_bFittingMarkers = true;
		foreach (int index, IEntitySource marker : markers)
			api.SetVariableValue(marker, null, "coords", positions[index].ToString(false));
		m_bFittingMarkers = false;
	}

	protected float EstimateLegSeconds(float distance, float targetSpeed, vector dynamics, inout float speed)
	{
		if (dynamics == vector.Zero)
		{
			if (targetSpeed <= 0) return -1;
			speed = targetSpeed;
			return distance / targetSpeed;
		}
		float seconds;
		float thrust = dynamics[0];
		while (distance > 0)
		{
			if (thrust <= 0 && speed <= 0.05) return -1;
			float step = Math.Min(distance, Math.Max(0.1, speed * 0.25));
			// Solve v_next^2 = v^2 + 2 distance (thrust - drag(v_next)) to keep coasting stable.
			float quadratic = 1 + 2 * step * dynamics[1];
			float linear = step * dynamics[2];
			float energy = speed * speed + 2 * thrust * step;
			if (energy <= 0) return -1;
			float nextSpeed = energy / (Math.Sqrt(linear * linear + quadratic * energy) + linear);
			seconds += 2 * step / (speed + nextSpeed);
			speed = nextSpeed;
			distance -= step;
		}
		return seconds;
	}

	protected void UpdatePreviewTimes(array<vector> points, array<float> speeds, array<float> throttles, bool valid)
	{
		array<MP_RouteWaypointEntity> waypoints = {};
		GetWaypoints(waypoints);
		MP_VehicleSequenceComponent sequence = GetSequence();
		float departure, cutoff;
		bool rough;
		bool timed = sequence && sequence.GetRoutePreviewTiming(departure, cutoff, rough);
		bool startLabelDrawn;
		string startLabel = string.Format("Start | Match +%1 s", departure.ToString(-1, 1));
		array<float> times = {};
		if (m_aPreviewTimes.Count() == points.Count()) times.Copy(m_aPreviewTimes);
		else
		{
			times.Insert(departure);
			float speed;
			for (int i = 1; valid && timed && i < points.Count(); i++)
			{
				float seconds = EstimateLegSeconds(vector.DistanceXZ(points[i - 1], points[i]), speeds[i - 1] / 3.6, sequence.GetRoutePreviewDynamics(throttles[i - 1]), speed);
				if (seconds < 0) break;
				times.Insert(times[i - 1] + seconds);
			}
		}
		foreach (MP_RouteWaypointEntity waypoint : waypoints)
		{
			if (timed && vector.DistanceXZ(WaypointPosition(waypoint), GetStartPosition()) < 0.1)
			{
				waypoint.m_sPreviewTiming = " | " + startLabel;
				startLabelDrawn = true;
				continue;
			}
			waypoint.m_sPreviewTiming = " | timing unavailable";
			if (!valid || !timed || waypoint.m_iPathPoint >= times.Count()) continue;
			float arrival = times[waypoint.m_iPathPoint];
			if (arrival < 0) continue;
			if (cutoff > 0 && arrival >= cutoff)
			{
				waypoint.m_sPreviewTiming = " | est. after cutoff";
				continue;
			}
			string estimate = "~";
			if (rough) estimate = "rough ~";
			waypoint.m_sPreviewTiming = string.Format(" | Match +%1%2 s", estimate, Math.Round(arrival));
		}
		m_sPreviewStartLabel = "";
		if (timed && !startLabelDrawn) m_sPreviewStartLabel = startLabel;
	}

	bool IsPreviewSelected()
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		IEntity boat = MP_VehicleSequenceComponent.FindVehicle(this);
		for (int i = 0; i < api.GetSelectedEntitiesCount(); i++)
		{
			IEntity selected = api.SourceToEntity(api.GetSelectedEntity(i));
			if (selected && (selected == this || selected == boat || selected.GetParent() == this)) return true;
		}
		return false;
	}

	bool IsPreviewEnabled()
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api.IsEntityVisible(api.EntityToSource(this))) return false;
		MP_VehicleSequenceComponent sequence = GetSequence();
		return !sequence || sequence.IsRoutePreviewEnabled();
	}

	void FitEventMarkers(MP_RouteWaypointEntity excluded = null)
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (m_bFittingMarkers || api.UndoOrRedoIsRestoring() || !api.IsDoingEditAction()) return;
		MP_VehiclePath path = Preview(excluded);
		if (!path) return;
		array<IEntitySource> markers = {};
		for (IEntity child = GetChildren(); child; child = child.GetSibling())
			if (MP_RouteEventEntity.Cast(child)) markers.Insert(api.EntityToSource(child));
		m_bFittingMarkers = true;
		// Setting an editor value recreates its entity, so keep sources rather than live child iterators.
		foreach (IEntitySource source : markers)
		{
			float distance;
			source.Get("m_fDistance", distance);
			vector corrected = CoordToLocal(path.PointAt(distance));
			vector current;
			source.Get("coords", current);
			if (vector.Distance(current, corrected) > 0.001) api.SetVariableValue(source, null, "coords", corrected.ToString(false));
		}
		m_bFittingMarkers = false;
	}

	// Authoring entities have no mesh and do not pass the renderer's visibility update test.
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src) { return EEntityFrameUpdateSpecs.CALL_ALWAYS; }

	override void _WB_GetBoundBox(inout vector min, inout vector max, IEntitySource src)
	{
		min = "-1 -1 -1";
		max = "1 1 1";
	}

	override bool _WB_ShouldShowBoundBox(IEntitySource src) { return false; }

	protected bool BuildEstimatedCourse(array<vector> points, array<float> speeds, array<float> throttles, MP_VehicleSequenceComponent sequence)
	{
		m_aPreviewTimes.Clear();
		m_aPreviewCourse.Clear();
		m_aPreviewSeconds.Clear();
		IEntity vehicle = MP_VehicleSequenceComponent.FindVehicle(this);
		if (!vehicle || !sequence || points.Count() < 2 || sequence.GetRouteTurnRadius(speeds[0]) <= 0) return false;
		MP_VehiclePath path = new MP_VehiclePath();
		if (!path.SetPoints(points).IsEmpty()) return false;
		path.m_bClosed = sequence.IsRouteLooped();
		path.m_aSpeeds.Copy(speeds);
		path.m_aThrottles.Copy(throttles);
		vector transform[4];
		vehicle.GetWorldTransform(transform);
		MP_VehicleRouteState state = sequence.CreateRoutePreviewState();
		state.Position = GetStartPosition();
		state.Heading = Math.Atan2(transform[2][0], transform[2][2]);
		float departure, cutoff;
		bool rough;
		sequence.GetRoutePreviewTiming(departure, cutoff, rough);
		foreach (vector point : points) m_aPreviewTimes.Insert(-1);
		m_aPreviewTimes[0] = departure;
		int nextArrival = 1;
		vector drawn = state.Position;
		m_aPreviewCourse.Insert(drawn);
		m_aPreviewSeconds.Insert(departure);
		int color = 0xFF3CDCFF;
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER;
		int step;
		for (step = 0; step < 81920; step++)
		{
			float speed = Math.Sqrt(state.Surge * state.Surge + state.Sway * state.Sway);
			float seconds = PREVIEW_STEP_SECONDS;
			if (cutoff > 0 && departure + state.Seconds + seconds >= cutoff)
			{
				m_sPreviewProblem = "Navigation cutoff; prediction stops here";
				break;
			}
			bool moving = sequence.AdvanceRoutePreview(path, state, seconds);
			while (nextArrival < points.Count() && path.m_fProgress >= path.m_aDistances[nextArrival])
			{
				m_aPreviewTimes[nextArrival] = departure + state.Seconds;
				nextArrival++;
			}
			if (vector.DistanceSqXZ(drawn, state.Position) >= 4)
			{
				m_aPreviewShapes.Insert(Shape.CreateLine(color, flags, drawn, state.Position, 3));
				m_aPreviewCourse.Insert(state.Position);
				m_aPreviewSeconds.Insert(departure + state.Seconds);
				drawn = state.Position;
			}
			float lookAhead = sequence.GetRoutePreviewLookAhead(speed * 3.6, path.ThrottleAtProgress());
			if (vector.DistanceXZ(state.Position, path.PointAt(path.m_fProgress)) > lookAhead)
			{
				m_sPreviewProblem = "Estimated course leaves the route; preview stops here";
				break;
			}
			if (path.m_bEnded)
			{
				if (vector.DistanceXZ(state.Position, points[points.Count() - 1]) <= Math.Max(3, lookAhead))
					m_aPreviewTimes[points.Count() - 1] = departure + state.Seconds;
				else m_sPreviewProblem = "Estimated stop falls short of the destination";
				break;
			}
			if ((path.m_bClosed || !sequence.GetRoutePreviewStopsAtEnd()) && path.m_fProgress >= path.GetLength()) break;
			if (!moving)
			{
				m_sPreviewProblem = "No thrust to reach the next waypoint";
				break;
			}
		}
		if (vector.DistanceSqXZ(drawn, state.Position) > 0.001)
		{
			m_aPreviewShapes.Insert(Shape.CreateLine(color, flags, drawn, state.Position, 3));
			m_aPreviewCourse.Insert(state.Position);
			m_aPreviewSeconds.Insert(departure + state.Seconds);
		}
		if (step == 81920 && m_sPreviewProblem.IsEmpty()) m_sPreviewProblem = "Prediction time limit reached";
		if (!m_sPreviewProblem.IsEmpty())
		{
			m_vPreviewProblemPosition = state.Position;
			m_aPreviewShapes.Insert(Shape.CreateSphere(0xFFFF6050, flags | ShapeFlags.WIREFRAME, state.Position, 3));
		}
		return true;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		if (!IsPreviewEnabled())
		{
			m_aPreviewShapes.Clear();
			m_aPreviewInputs.Clear();
			m_aPreviewWaypoints.Clear();
			return;
		}
		MP_VehicleSequenceComponent sequence = GetSequence();
		if (sequence) sequence.BeginRoutePreview();
		if (PreviewInputsChanged(sequence)) RebuildPreview(sequence);
		if (sequence) sequence.EndRoutePreview();
		if (!IsPreviewSelected()) return;
		if (!m_sPreviewStartLabel.IsEmpty())
		{
			vector start = GetStartPosition();
			DebugTextWorldSpace.Create(GetWorld(), m_sPreviewStartLabel, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA,
				start[0], start[1] + 2, start[2], 14, 0xFF3CDCFF, 0xD0000000);
		}
		if (!m_sPreviewProblem.IsEmpty())
		{
			vector position = m_vPreviewProblemPosition;
			DebugTextWorldSpace.Create(GetWorld(), m_sPreviewProblem, DebugTextFlags.ONCE | DebugTextFlags.CENTER | DebugTextFlags.FACE_CAMERA,
				position[0], position[1] + 4, position[2], 14, 0xFFFF6050, 0xD0000000);
		}
	}

	protected void RebuildPreview(MP_VehicleSequenceComponent sequence)
	{
		m_aPreviewShapes.Clear();
		m_aPreviewCourse.Clear();
		m_aPreviewSeconds.Clear();
		float speed = 20;
		if (sequence) speed = sequence.GetRouteSpeed();
		array<vector> points = {};
		array<float> speeds = {};
		map<MP_RouteWaypointEntity, string> problems = new map<MP_RouteWaypointEntity, string>();
		array<float> throttles = {};
		string problem = Build(speed, points, speeds, null, throttles, problems);
		if (problem.IsEmpty() && sequence) problem = sequence.GetRoutePreviewProblem();
		m_aPreviewTimes.Clear();
		m_sPreviewProblem = problem;
		m_vPreviewProblemPosition = GetOrigin();
		array<MP_RouteWaypointEntity> waypoints = {};
		GetWaypoints(waypoints);
		foreach (MP_RouteWaypointEntity waypoint : waypoints)
		{
			waypoint.m_sPreviewProblem = "";
			problems.Find(waypoint, waypoint.m_sPreviewProblem);
		}
		bool estimated = problem.IsEmpty() && BuildEstimatedCourse(points, speeds, throttles, sequence);
		UpdatePreviewTimes(points, speeds, throttles, problem.IsEmpty());
		int color = 0xFF3CDCFF;
		if (!problem.IsEmpty()) color = 0xFFFF6050;
		int flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER;
		if (!estimated)
		{
			for (int i = 1; i < points.Count(); i++) m_aPreviewShapes.Insert(Shape.CreateLine(color, flags, points[i - 1], points[i], 3));
		}

	}

#endif
}
