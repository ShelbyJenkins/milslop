// The steps of a direct move's recovery, in order.
enum MP_EDirectRecovery
{
	DRIVING,
	PAUSE,
	RETRY,
	SETTLE,
	REVERSE,
	LAST_TRY,
	LEAVE
}

// Shared driving state owned by a native navigator or a boat sequence.
class MP_VehicleNavigationDriver
{
	IEntity m_Owner;
	// Move an intermediate waypoint before native AI enters its 15 m completion radius.
	static const float TURN_RELEASE_METRES = 20;
	// The course turns by more than 20 degrees.
	protected static const float SHARP_TURN_COSINE = 0.94;
	protected static const float NATIVE_PATH_TIMEOUT_MS = 8000;
	protected static const float NATIVE_CHECK_SECONDS = 0.2;

	ref MP_VehiclePath m_Path = new MP_VehiclePath();
	bool m_bFullThrottle;
	bool m_bStopAtEnd = true;
	int m_iLastGroundPoint = -1;
	int m_iReturnGroundPoint = -1;
	float m_fHandoverDistance = 25;
	float m_fWaypointLead = 60;
	float m_fWaypointSpacing = 20;
	float m_fOverrun = 60;
	float m_fTurnRadius;
	float m_fLookAhead;
	float m_fVariation;

	protected IEntity m_Vehicle;
	protected CarControllerComponent m_Controller;
	protected VehicleWheeledSimulation m_Simulation;
	protected BuoyancyComponent m_Buoyancy;
	protected IEntity m_Pilot;
	protected SCR_AIGroup m_Group;
	protected AIWaypoint m_Waypoint;
	protected bool m_bWaypointCompleted;
	protected bool m_bWaypointRemoved;
	protected bool m_bDriving;
	protected bool m_bUncrewed;
	protected bool m_bStarted;
	protected bool m_bGroundDriver;
	// Native AI drives the rest of the course: a dry course, or the land after the water.
	protected bool m_bNativeToEnd;
	protected bool m_bLockedControls;
	protected bool m_bWater;
	// Course distances of native AI's waypoint and of the end of its land.
	protected float m_fWaypointDistance;
	protected float m_fNativeEnd;
	protected float m_fModeSeconds;
	protected float m_fWaterShare;
	protected float m_fStarted;
	protected float m_fTrim;
	// The ground points of the course being driven: the authored ones, or those
	// planned for a supplied course.
	protected int m_iCourseLastGround = -1;
	protected int m_iCourseReturnGround = -1;
	protected MP_ControlRule m_Controls;
	protected bool m_bArrived;
	protected float m_fThrottleScale = 1;
	protected float m_fSteeringScale = 1;
	// World points a consumer supplied in place of the named Path, until navigation stops.
	protected ref array<vector> m_aCourse;
	protected bool m_bDirectMove;
	protected bool m_bDirectStopAtEnd;
	protected float m_fDirectSpeedKmh;
	protected float m_fDirectThrottle;
	protected float m_fNativeHandoffUntil;
	protected float m_fNextNativeCheck;
	protected bool m_bJoiningNativePath;
	protected static const float DIRECT_UPDATE_SECONDS = 0.1;
	protected float m_fDirectCountdown;
	protected float m_fDirectElapsed;
	protected vector m_vDirectInput;
	protected ref array<float> m_aForwardRatios;
	// The car controller can restore its gear between physics steps even with the pilot locked.
	protected int m_iDirectGear;
	protected float m_fNextDirectShiftAt;
	// A direct move that advances less than STUCK_METRES along its course in STUCK_SECONDS
	// stops, tries again, stops, reverses straight and tries once more; then its driver leaves.
	protected static const float STUCK_SECONDS = 15;
	protected static const float STUCK_METRES = 2;
	protected MP_EDirectRecovery m_eRecovery;
	protected float m_fRecoverySeconds;
	protected float m_fRecoveryMark;

	//! The navigator may belong to an authoring entity beneath its vehicle.
	IEntity GetVehicle()
	{
		if (!m_Vehicle) m_Vehicle = MP_VehicleSequenceComponent.FindVehicle(m_Owner);
		return m_Vehicle;
	}

	bool InitializeVehicle()
	{
		IEntity vehicle = GetVehicle();
		if (!vehicle) return false;
		m_Controller = CarControllerComponent.Cast(vehicle.FindComponent(CarControllerComponent));
		m_Simulation = VehicleWheeledSimulation.Cast(vehicle.FindComponent(VehicleWheeledSimulation));
		m_Buoyancy = BuoyancyComponent.Cast(vehicle.FindComponent(BuoyancyComponent));
		return m_Controller && m_Simulation;
	}

	MP_VehiclePath GetPath() { return m_Path; }
	float GetDirectCourseLead(float speedKmh) { return Math.Max(60, GetLookAheadDistance(speedKmh / 3.6) * 2); }
	bool IsRunning() { return m_bDriving; }
	bool IsDrivingDirect(SCR_AIGroup group) { return m_bDirectMove && m_bDriving && m_Group == group; }
	bool IsFollowingPath() { return m_bDriving && !m_Controls; }
	bool IsWaitingForPilot() { return false; }
	bool HasArrived() { return m_bArrived; }
	bool UsesScriptedControls() { return !m_bGroundDriver && ControlsPilot(); }

	bool WaitForNativeDriver(SCR_AIGroup group, float remaining, out bool refresh)
	{
		refresh = false;
		if (!m_Pilot || !IsDrivingDirect(group) || !ControlsPilot() || m_bWater) return false;
		IEntity car = GetVehicle();
		Physics physics = car.GetPhysics();
		if (!physics) return false;
		float now = car.GetWorld().GetWorldTime();
		vector forward = car.GetTransformAxis(2);
		float speed = vector.DotXZ(physics.GetVelocity(), forward);
		if (speed < 0.6 || remaining <= speed * NATIVE_CHECK_SECONDS || (m_fNativeHandoffUntil > 0 && now >= m_fNativeHandoffUntil)) return false;
		if (m_fNativeHandoffUntil > 0 && now < m_fNextNativeCheck) return true;
		AICarMovementComponent move = AICarMovementComponent.Cast(car.FindComponent(AICarMovementComponent));
		CharacterControllerComponent pilot = CharacterControllerComponent.Cast(m_Pilot.FindComponent(CharacterControllerComponent));
		if (!move || !pilot) return false;
		CharacterInputContext input = pilot.GetInputContext();
		if (!input) return false;
		bool braking = input.GetVehicleBrake() >= 0.05;
		array<vector> path = {};
		if (!m_bJoiningNativePath || !braking) move.GetCurrentPath(path);
		vector position = car.GetOrigin();
		if (path.Count() > 1 && !braking && (input.GetVehicleThrottle() > 0.05
			|| vector.DotXZ(forward, path[1] - position) > 3)) return false;
		if (!HasHandoffClearance(car, move, speed)) return false;
		if (m_fNativeHandoffUntil == 0)
		{
			m_fNativeHandoffUntil = now + NATIVE_PATH_TIMEOUT_MS;
			m_fDirectSpeedKmh = Math.Min(m_fDirectSpeedKmh, Math.Min(speed * 3.6, 12));
			m_fDirectThrottle = -1;
		}
		m_fNextNativeCheck = now + 1000 * NATIVE_CHECK_SECONDS;

		// Join the forward segment. The native path can start with a turn back to where planning began.
		if (!m_bJoiningNativePath && path.Count() > 1)
		{
			int i = 1;
			while (i < path.Count() && vector.DotXZ(forward, path[i] - position) < 3) i++;
			if (i == path.Count()) return false;
			array<vector> line = {path[i - 1]};
			for (int node = i; node < path.Count(); node++) line.Insert(path[node]);
			if (!m_Path.SetPoints(line).IsEmpty()) return false;
			m_Path.Join(position);
			m_bJoiningNativePath = true;
			refresh = i > 1;
			if (refresh) m_fNativeHandoffUntil = now + NATIVE_PATH_TIMEOUT_MS;
		}
		return true;
	}

	protected bool HasHandoffClearance(IEntity car, AICarMovementComponent move, float speed)
	{
		vector pose[4];
		car.GetWorldTransform(pose);
		vector normal;
		int contacts;
		for (int wheel = 0; wheel < m_Simulation.WheelCount(); wheel++)
		{
			if (!m_Simulation.WheelHasContact(wheel)) continue;
			normal += m_Simulation.WheelGetContactNormal(wheel);
			contacts++;
		}
		if (contacts < 2) return false;
		normal.Normalize();
		// Braking pitches the body into the road. Sweep along the surface under the wheels.
		vector travel = (pose[2] - normal * vector.Dot(pose[2], normal)).Normalized();
		TraceOBB sweep = new TraceOBB();
		car.GetBounds(sweep.Mins, sweep.Maxs);
		sweep.Mins[1] = Math.Lerp(sweep.Mins[1], sweep.Maxs[1], 0.15);
		sweep.Start = pose[3] + pose[2] * sweep.Maxs[2];
		sweep.Mins[2] = 0;
		sweep.Maxs[2] = 0.1;
		for (int i = 0; i < 3; i++) sweep.Mat[i] = pose[i];
		sweep.End = sweep.Start + travel * (Math.Max(4, GetStoppingDistance(speed)) + speed * NATIVE_CHECK_SECONDS);
		sweep.Flags = TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN;
		sweep.Exclude = car;
		sweep.LayerMask = EPhysicsLayerDefs.VehicleSimple;
		AIPathfindingComponent navmesh = move.GetPathfindingComponent();
		vector ground;
		return navmesh && navmesh.GetClosestPositionOnNavmesh(sweep.Start + travel * 5, "1 2 1", ground) && car.GetWorld().TraceMove(sweep, null) >= 1;
	}

	protected bool ControlsPilot()
	{
		if (!m_bDriving || !m_Controller || !GetVehicle()) return false;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetVehicle());
		if (m_bUncrewed) return seat && !seat.GetOccupant();
		return MP_VehicleCrew.IsConscious(m_Pilot) && !MP_VehicleCrew.IsPlayer(m_Pilot) && MP_VehicleCrew.IsPilotSeated(GetVehicle(), m_Pilot);
	}

	protected bool InitializeCourse(bool readPath = true)
	{
		string reason;
		if (!InitializeVehicle() || !GetVehicle().GetPhysics())
			reason = "the navigator needs a wheeled vehicle with physics";
		else if (!m_Path)
			reason = "the navigator has no Path";
		else if (readPath)
		{
			if (m_aCourse) reason = m_Path.SetPoints(m_aCourse);
			else reason = m_Path.ReadPath(GetVehicle().GetWorld());
		}
		if (reason == string.Empty && m_Path.m_aPoints.Count() < 2) reason = "Course needs at least two points";
		if (!m_aCourse)
		{
			m_iCourseLastGround = m_iLastGroundPoint;
			m_iCourseReturnGround = m_iReturnGroundPoint;
		}
		if (!m_bDirectMove && reason == string.Empty && (m_iCourseLastGround == 0 || m_iCourseLastGround >= m_Path.m_aPoints.Count()))
			reason = "Last Ground Point must be -1 or an existing point after the start";
		if (!m_bDirectMove && reason == string.Empty && m_iCourseReturnGround >= 0
			&& (m_iCourseReturnGround <= Math.Max(0, m_iCourseLastGround) || m_iCourseReturnGround >= m_Path.m_aPoints.Count() - 1 || m_Path.m_bClosed))
			reason = "Return Ground Point needs an open course, a point after Last Ground Point and a further ground waypoint";
		if (reason != string.Empty)
		{
			PrintFormat("MotorPool navigation: %1", reason, level: LogLevel.ERROR);
			return false;
		}
		if (readPath)
		{
			m_Path.m_fProgress = -1;
			m_Path.m_bBraking = false;
			m_Path.m_bEnded = false;
		}
		return true;
	}

	bool Start(IEntity pilot, SCR_AIGroup group = null)
	{
		if (m_bDriving) return false;
		m_Controls = null;
		if (!InitializeCourse()) return false;
		return StartDriving(pilot, group);
	}

	bool StartSequence(MP_VehicleSequenceRule rule, float startTime = -1)
	{
		if (m_bDriving || !InitializeVehicle()) return false;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetVehicle());
		if (!seat) return false;
		IEntity pilot = seat.GetOccupant();
		if (MP_VehicleCrew.IsPlayer(pilot)) return false;
		SCR_AIGroup group;
		if (pilot)
		{
			AIControlComponent control = AIControlComponent.Cast(pilot.FindComponent(AIControlComponent));
			if (control && control.GetControlAIAgent()) group = SCR_AIGroup.Cast(control.GetControlAIAgent().GetParentGroup());
		}
		m_Controls = MP_ControlRule.Cast(rule);
		MP_PathRule path = MP_PathRule.Cast(rule);
		if (path)
		{
			m_Path = path.m_Path;
			m_bStopAtEnd = path.m_bStopAtEnd;
			if (!InitializeCourse(false)) return false;
		}
		else if (!m_Controls) return false;
		if (!StartDriving(pilot, group)) return false;
		if (startTime >= 0) m_fStarted = startTime;
		return true;
	}

	bool SetEngineRunning(bool running)
	{
		if (!InitializeVehicle()) return false;
		return MP_EngineRule.SetNativeEngineRunning(GetVehicle(), running);
	}

	bool StartDirectCourse(IEntity pilot, SCR_AIGroup group, notnull array<vector> points, bool stopAtEnd, float speedKmh, float throttle)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient()) return false;
		if (speedKmh <= 0 || throttle < -1 || throttle > 1) return false;
		if (!InitializeVehicle() || !m_Path || points.Count() < 2) return false;
		bool redirect = m_bDriving && m_bDirectMove && pilot == m_Pilot && group == m_Group;
		if (m_bDriving && !redirect) Stop();
		if (!redirect)
		{
			m_iDirectGear = m_Simulation.GetGear();
			m_fNextDirectShiftAt = 0;
		}
		m_bDirectMove = true;
		m_fNativeHandoffUntil = 0;
		m_bJoiningNativePath = false;
		m_bDirectStopAtEnd = stopAtEnd;
		m_fDirectSpeedKmh = speedKmh;
		m_fDirectThrottle = throttle;
		m_fDirectCountdown = 0;
		m_fDirectElapsed = 0;
		m_fTrim = 0;
		m_eRecovery = MP_EDirectRecovery.DRIVING;
		m_fRecoverySeconds = 0;
		m_fRecoveryMark = 0;
		m_Controls = null;
		m_aCourse = points;
		if (InitializeCourse())
		{
			m_bArrived = false;
			if (redirect) return true;
			if (StartDriving(pilot, group))
			{
				TakeScriptedControl();
				m_bStarted = true;
				return true;
			}
		}
		Stop();
		m_aCourse = null;
		m_bDirectMove = false;
		return false;
	}

	protected bool StartDriving(IEntity pilot, SCR_AIGroup group)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient() || m_bDriving || !m_Controller || !m_Simulation
			|| !GetVehicle().GetPhysics() || m_Controller.ArePilotControlsLocked()) return false;
		m_Pilot = pilot;
		m_Group = group;
		m_bUncrewed = !pilot;
		m_bDriving = true;
		if (!ControlsPilot() || (m_bUncrewed && !CanDriveUncrewed()) || (pilot && !pilot.FindComponent(AIControlComponent)))
		{
			m_bDriving = false;
			m_Pilot = null;
			m_Group = null;
			return false;
		}
		m_bWater = m_Buoyancy && m_Buoyancy.IsInWater() && GroundedWheels() < 2;
		if (!m_aCourse)
			m_bNativeToEnd = !m_Controls && m_iCourseReturnGround >= 1
				&& m_Path.m_fProgress >= m_Path.m_aDistances[m_iCourseReturnGround];
		m_bStarted = false;
		m_bGroundDriver = UsesGroundDriver();
		if (m_Group && !m_bDirectMove)
		{
			m_Group.GetOnWaypointCompleted().Insert(OnWaypointCompleted);
			m_Group.GetOnWaypointRemoved().Insert(OnWaypointRemoved);
		}
		if (m_bGroundDriver && !PrepareGroundDriver(GetNativeEnd()))
		{
			Stop();
			return false;
		}
		MP_VehicleAI.PauseDriver(m_Pilot, m_Group);
		m_fStarted = GetVehicle().GetWorld().GetWorldTime();
		m_fTrim = 0;
		m_bArrived = false;
		m_fThrottleScale = 1 + Math.RandomFloat(-1, 1) * m_fVariation / 100;
		m_fSteeringScale = 1 + Math.RandomFloat(-1, 1) * m_fVariation / 100;
		if (m_bWater) m_fWaterShare = 1;
		else m_fWaterShare = 0;
		m_fModeSeconds = 0;
		m_Controller.SetPersistentHandBrake(false);
		if (!m_Controls) SetEngineRunning(true);
		return true;
	}

	// Follows an open course of world points in place of the named Path,
	// and runs on past its last point by Overrun. Native AI
	// drives the land, scripted control takes over Handover Distance before the first water on the
	// course, and native AI resumes at the shore after the last. A new course for the same crew
	// replaces the current one without stopping.
	bool StartCourse(IEntity pilot, SCR_AIGroup group, notnull array<vector> points)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient() || !GetVehicle()) return false;
		if (points.Count() < 2)
		{
			Print("MotorPool navigation: a supplied course needs two points", LogLevel.ERROR);
			return false;
		}
		bool redirect = m_bDriving && !m_bDirectMove && pilot == m_Pilot && group == m_Group;
		if (m_bDriving && !redirect) Stop();
		m_Controls = null;
		m_aCourse = {points[0]};
		for (int point = 1; point < points.Count(); point++)
		{
			vector leg = points[point] - points[point - 1];
			m_aCourse.Insert(points[point] + Vector(leg[2], 0, -leg[0]) * (Math.RandomFloat(-1, 1) * m_fVariation / 100));
		}
		vector lastLeg = m_aCourse[m_aCourse.Count() - 1] - m_aCourse[m_aCourse.Count() - 2];
		lastLeg[1] = 0;
		if (m_fOverrun > 0 && lastLeg.Length() > 0)
			m_aCourse.Insert(m_aCourse[m_aCourse.Count() - 1] + lastLeg.Normalized() * m_fOverrun);
		PlanWater();
		if (redirect) return Redirect();
		if (Start(pilot, group)) return true;
		m_aCourse = null;
		m_bNativeToEnd = false;
		return false;
	}

	// Samples the supplied course every two metres for its first and last water. Native AI's land
	// ends at the shore before the first and resumes at the shore after the last when more course
	// follows. A dry course is native AI's.
	protected void PlanWater()
	{
		BaseWorld world = GetVehicle().GetWorld();
		float waterY;
		float firstWet = -1;
		float lastWet = -1;
		float length;
		for (int leg = 1; leg < m_aCourse.Count(); leg++)
		{
			float span = vector.DistanceXZ(m_aCourse[leg - 1], m_aCourse[leg]);
			for (float along = 0; along < span; along += 2)
			{
				if (!MP_PadVehicleSpawnComponent.TryGetStillWaterY(world, vector.Lerp(m_aCourse[leg - 1], m_aCourse[leg], along / span), waterY))
					continue;
				if (firstWet < 0) firstWet = length + along;
				lastWet = length + along;
			}
			length += span;
		}
		m_iCourseLastGround = -1;
		m_iCourseReturnGround = -1;
		m_bNativeToEnd = firstWet < 0;
		if (m_bNativeToEnd) return;
		bool returns = lastWet + 2 < length - 1;
		bool ashore = firstWet - 2 > m_fHandoverDistance;
		if (returns) InsertCoursePoint(lastWet + 2);
		if (ashore)
		{
			InsertCoursePoint(firstWet - 2);
			m_iCourseLastGround = FindCoursePoint(firstWet - 2);
		}
		if (returns) m_iCourseReturnGround = FindCoursePoint(lastWet + 2);
	}

	// Adds a course point at a level distance along the course, unless one stands within half a metre.
	protected void InsertCoursePoint(float distance)
	{
		float travelled;
		for (int point = 1; point < m_aCourse.Count(); point++)
		{
			float span = vector.DistanceXZ(m_aCourse[point - 1], m_aCourse[point]);
			if (distance < travelled + span - 0.5)
			{
				if (distance > travelled + 0.5)
					m_aCourse.InsertAt(vector.Lerp(m_aCourse[point - 1], m_aCourse[point], (distance - travelled) / span), point);
				return;
			}
			travelled += span;
		}
	}

	// The course point nearest a level distance along the course.
	protected int FindCoursePoint(float distance)
	{
		int nearest;
		float nearestGap = Math.AbsFloat(distance);
		float travelled;
		for (int point = 1; point < m_aCourse.Count(); point++)
		{
			travelled += vector.DistanceXZ(m_aCourse[point - 1], m_aCourse[point]);
			float gap = Math.AbsFloat(travelled - distance);
			if (gap >= nearestGap) continue;
			nearest = point;
			nearestGap = gap;
		}
		return nearest;
	}

	// Native AI drives the course up to a distance along it.
	protected bool PrepareGroundDriver(float end)
	{
		string reason;
		if (!MP_VehicleAI.PrepareDriver(GetVehicle(), m_Pilot, m_Group, reason))
		{
			PrintFormat("MotorPool navigation: %1", reason, level: LogLevel.ERROR);
			return false;
		}
		m_fNativeEnd = end;
		return PlaceWaypoint(GetWaypointDistance(Math.Max(m_Path.m_fProgress, 0)));
	}

	protected float GetNativeEnd()
	{
		if (m_bNativeToEnd)
		{
			// A native waypoint completes 15 m early; a named path needs an overrun.
			float end = m_Path.GetLength();
			if (!m_aCourse) end += 60;
			return end;
		}
		return m_Path.m_aDistances[m_iCourseLastGround];
	}

	protected float GetWaypointDistance(float progress)
	{
		float target = Math.Min(progress + m_fWaypointLead, m_fNativeEnd);
		for (int point = m_Path.SegmentAt(progress + TURN_RELEASE_METRES) + 1; point < m_Path.m_aPoints.Count() - 1; point++)
		{
			float distance = m_Path.m_aDistances[point];
			if (distance >= target) break;
			vector incoming = m_Path.m_aPoints[point] - m_Path.m_aPoints[point - 1];
			vector outgoing = m_Path.m_aPoints[point + 1] - m_Path.m_aPoints[point];
			incoming[1] = 0;
			outgoing[1] = 0;
			if (vector.Dot(incoming.Normalized(), outgoing.Normalized()) < SHARP_TURN_COSINE) return distance;
		}
		return target;
	}

	// A point a distance along the course, carrying on along its last leg past the end.
	protected vector GetCoursePoint(float distance)
	{
		if (distance <= m_Path.GetLength()) return m_Path.PointAt(distance);
		int last = m_Path.m_aPoints.Count() - 1;
		vector direction = m_Path.m_aPoints[last] - m_Path.m_aPoints[last - 1];
		direction[1] = 0;
		direction.Normalize();
		return m_Path.m_aPoints[last] + direction * (distance - m_Path.GetLength());
	}

	protected bool PlaceWaypoint(float distance)
	{
		vector point = GetCoursePoint(distance);
		point[1] = GetVehicle().GetWorld().GetSurfaceY(point[0], point[2]);
		bool following = MP_VehicleAI.RetargetWaypoint(m_Group, m_Waypoint, point);
		if (!following)
		{
			SCR_AIWaypoint next = MP_VehicleAI.CreateWaypoint(GetVehicle().GetWorld(), point);
			if (!next) return false;
			MP_VehicleAI.DeleteWaypoint(m_Group, m_Waypoint);
			m_Waypoint = next;
		}
		m_fWaypointDistance = distance;
		m_bWaypointCompleted = false;
		m_bWaypointRemoved = false;
		if (!following && m_bGroundDriver && m_bStarted) m_Group.AddWaypointToGroup(m_Waypoint);
		return true;
	}

	protected void OnWaypointCompleted(AIWaypoint waypoint)
	{
		if (waypoint == m_Waypoint) m_bWaypointCompleted = true;
	}

	protected void OnWaypointRemoved(AIWaypoint waypoint)
	{
		if (waypoint == m_Waypoint) m_bWaypointRemoved = true;
	}

	protected void ReturnToGroundDriver()
	{
		m_bNativeToEnd = true;
		if (!PrepareGroundDriver(GetNativeEnd()))
		{
			Stop();
			return;
		}
		ApplyInput(0, 0, 0);
		m_Controller.LockPilotControls(false);
		m_bLockedControls = false;
		m_bGroundDriver = true;
		MP_VehicleAI.FollowWaypoints(m_Pilot, m_Group, {m_Waypoint});
	}

	// Takes a new supplied course while driving: native AI's waypoint moves onto it on land, and
	// scripted control carries on afloat or near the water.
	protected bool Redirect()
	{
		if (!InitializeCourse())
		{
			Stop();
			return false;
		}
		m_bArrived = false;
		if (!UsesGroundDriver())
		{
			if (m_bGroundDriver && m_bStarted) TakeScriptedControl();
			else MP_VehicleAI.DeleteWaypoint(m_Group, m_Waypoint);
			m_bGroundDriver = false;
			return true;
		}
		bool prepared;
		if (m_bGroundDriver)
		{
			m_fNativeEnd = GetNativeEnd();
			prepared = PlaceWaypoint(GetWaypointDistance(0));
		}
		else prepared = PrepareGroundDriver(GetNativeEnd());
		if (!prepared)
		{
			Stop();
			return false;
		}
		if (m_bGroundDriver) return true;
		if (m_bLockedControls)
		{
			ApplyInput(0, 0, 0);
			m_Controller.LockPilotControls(false);
			m_bLockedControls = false;
		}
		m_bGroundDriver = true;
		if (m_bStarted) MP_VehicleAI.FollowWaypoints(m_Pilot, m_Group, {m_Waypoint});
		return true;
	}

	protected void TakeScriptedControl()
	{
		MP_VehicleAI.PauseDriver(m_Pilot, m_Group);
		MP_VehicleAI.DeleteWaypoint(m_Group, m_Waypoint);
		m_bGroundDriver = false;
		m_Controller.LockPilotControls(true);
		m_bLockedControls = true;
		m_fTrim = 0;
	}

	// Called when native AI's move fails. Native AI that cannot reach the final dry waypoint from
	// within Handover Distance and one Waypoint Lead of it hands over to scripted control, which
	// drives into the water. Anywhere else the move is sent again.
	bool TakeOverFailedMove()
	{
		if (!m_bDriving || !m_bStarted || !m_bGroundDriver || m_bNativeToEnd || m_iCourseLastGround < 1
			|| vector.DistanceXZ(GetVehicle().GetOrigin(), m_Path.m_aPoints[m_iCourseLastGround]) > m_fHandoverDistance + m_fWaypointLead)
			return false;
		TakeScriptedControl();
		PrintFormat("MP_NAVIGATION vehicle=%1 event=handover_after_failed_move progress=%2 position=%3", GetVehicle().GetName(), m_Path.m_fProgress, GetVehicle().GetOrigin(), level: LogLevel.DEBUG);
		return true;
	}

	void Stop(bool pauseDriver = true)
	{
		if (!m_bDriving) return;
		m_bDriving = false;
		if (m_Group && !m_bDirectMove)
		{
			m_Group.GetOnWaypointCompleted().Remove(OnWaypointCompleted);
			m_Group.GetOnWaypointRemoved().Remove(OnWaypointRemoved);
		}
		m_aCourse = null;
		m_bDirectMove = false;
		m_bNativeToEnd = false;
		if (pauseDriver) MP_VehicleAI.PauseDriver(m_Pilot, m_Group);
		MP_VehicleAI.DeleteWaypoint(m_Group, m_Waypoint);
		if (m_bLockedControls && m_Controller) m_Controller.LockPilotControls(false);
		m_bLockedControls = false;
		if (m_Controller && (pauseDriver || !m_bGroundDriver))
		{
			m_Controller.SetPersistentHandBrake(false);
			PilotCompartmentSlot seat = m_Controller.GetPilotCompartmentSlot();
			if (!seat || !MP_VehicleCrew.IsPlayer(seat.GetOccupant())) ReleaseInput();
		}
		m_Pilot = null;
		m_Group = null;
	}

	void CopyConfigurationTo(MP_VehicleNavigationDriver next)
	{
		next.m_Path.m_sPath = m_Path.m_sPath;
		next.m_Path.m_fStartTime = m_Path.m_fStartTime;
		next.m_Path.m_fStopTime = m_Path.m_fStopTime;
		next.m_Path.m_fSpeed = m_Path.m_fSpeed;
		next.m_bFullThrottle = m_bFullThrottle;
		next.m_bStopAtEnd = m_bStopAtEnd;
		next.m_iLastGroundPoint = m_iLastGroundPoint;
		next.m_iReturnGroundPoint = m_iReturnGroundPoint;
		next.m_fHandoverDistance = m_fHandoverDistance;
		next.m_fWaypointLead = m_fWaypointLead;
		next.m_fWaypointSpacing = m_fWaypointSpacing;
		next.m_fOverrun = m_fOverrun;
		next.m_fTurnRadius = m_fTurnRadius;
		next.m_fLookAhead = m_fLookAhead;
		next.m_fVariation = m_fVariation;
	}
	void Simulate(float timeSlice)
	{
		if (!m_bGroundDriver) Drive(timeSlice);
	}

	void Update(float timeSlice)
	{
		if (!m_bDriving) return;
		// The physics step decides; the driver leaves outside it. Its consumer gives the foot orders.
		if (m_bDirectMove && m_eRecovery == MP_EDirectRecovery.LEAVE)
		{
			IEntity pilot = m_Pilot;
			SCR_AIGroup group = m_Group;
			Stop();
			MP_VehicleAI.LeaveVehicle(GetVehicle(), pilot, group);
			return;
		}
		if (m_bGroundDriver || !m_bStarted) Drive(timeSlice);
		else if (!ControlsPilot()) Stop();
		if (!m_bDriving || m_bGroundDriver) return;
		WakeVehicle();
	}

	void Shutdown()
	{
		Stop();
	}

	void Drive(float timeSlice)
	{
		if (!m_bDriving) return;
		if (!ControlsPilot() || !MP_VehicleCrew.IsAlive(GetVehicle()))
		{
			Stop();
			return;
		}
		if (m_bGroundDriver && (!m_Group || (!m_bWaypointCompleted && (m_bWaypointRemoved || !m_Waypoint))))
		{
			Stop(pauseDriver: false);
			return;
		}
		if (m_Controls)
		{
			if (!m_bStarted) { TakeScriptedControl(); m_bStarted = true; }
			float throttle;
			if (m_Controls.m_bEngineRunning) throttle = Math.Clamp(m_Controls.m_fThrottle, -1, 1);
			ApplyInput(throttle, Math.Clamp(m_Controls.m_fSteering, -1, 1), 0);
			return;
		}
		float elapsed = (GetVehicle().GetWorld().GetWorldTime() - m_fStarted) / 1000;
		if (!m_bDirectMove && m_Path.m_fStopTime > 0 && elapsed >= m_Path.m_fStopTime)
		{
			m_Path.m_bEnded = true;
			Stop();
			return;
		}
		if (!m_bDirectMove && elapsed < Math.Max(m_Path.m_fStartTime, 0)) return;
		if (!m_bStarted)
		{
			m_bStarted = true;
			m_Controller.SetPersistentHandBrake(false);
			if (m_bGroundDriver)
				MP_VehicleAI.FollowWaypoints(m_Pilot, m_Group, {m_Waypoint});
			else TakeScriptedControl();
		}
		if (m_bDirectMove)
		{
			m_fDirectElapsed += timeSlice;
			m_fDirectCountdown -= timeSlice;
			if (m_fDirectCountdown > 0)
			{
				ApplyInput(m_vDirectInput[0], m_vDirectInput[1], m_vDirectInput[2]);
				return;
			}
			timeSlice = m_fDirectElapsed;
			m_fDirectElapsed = 0;
			m_fDirectCountdown = Math.Max(0, m_fDirectCountdown + DIRECT_UPDATE_SECONDS);
		}
		FollowCourse(timeSlice);
	}

	protected void FollowCourse(float timeSlice)
	{
		UpdateSurface(timeSlice);
		vector pose[4];
		GetVehicle().GetWorldTransform(pose);
		Physics physics = GetVehicle().GetPhysics();
		vector velocity = physics.GetVelocity();
		float surge = vector.DotXZ(velocity, pose[2]);
		float speed = Math.Max(1, m_Path.m_fSpeed) / 3.6;
		if (m_bDirectMove) speed = m_fDirectSpeedKmh / 3.6;
		if (m_Path.m_fProgress < 0) m_Path.Join(pose[3]);
		float lookAhead = GetLookAheadDistance(speed);
		m_Path.Advance(pose[3], Math.Max(60, lookAhead * 2));
		bool stopAtEnd = m_bStopAtEnd;
		if (m_bDirectMove) stopAtEnd = m_bDirectStopAtEnd;
		vector target = m_Path.TargetAhead(pose[3], lookAhead, stopAtEnd);
		if (m_Path.m_bEnded)
		{
			if (!m_bGroundDriver) ApplyInput(0, 0, 1 - m_fWaterShare);
			return;
		}
		if (m_bDirectMove && !Recover(timeSlice)) return;
		if (m_bGroundDriver)
		{
			if (!m_bWaypointCompleted && m_Group.GetCurrentWaypoint() != m_Waypoint) return;
			bool endReached = m_bWaypointCompleted && m_fWaypointDistance == m_fNativeEnd;
			if (m_fWaypointDistance < m_fNativeEnd)
			{
				float progress = m_Path.m_fProgress;
				if (m_bWaypointCompleted) progress = Math.Max(progress, m_fWaypointDistance);
				float next = GetWaypointDistance(progress);
				if (next > m_fWaypointDistance && (next - m_fWaypointDistance >= m_fWaypointSpacing
					|| next >= m_fNativeEnd || m_fWaypointDistance - progress <= TURN_RELEASE_METRES))
				{
					if (!PlaceWaypoint(next)) { Stop(); return; }
				}
			}
			if (m_bNativeToEnd)
			{
				if (endReached && vector.DistanceXZ(velocity, vector.Zero) < 0.6)
				{
					m_Path.m_bEnded = true;
					m_bArrived = m_bStopAtEnd && !m_Path.m_bClosed;
				}
				return;
			}
			if (!endReached && (m_Path.m_fProgress < m_fNativeEnd - m_fHandoverDistance
				|| vector.DistanceXZ(pose[3], m_Path.m_aPoints[m_iCourseLastGround]) > m_fHandoverDistance))
				return;
			TakeScriptedControl();
		}
		else if (!m_bDirectMove && !m_bUncrewed && CanUseGroundDriver() && !m_bNativeToEnd && m_iCourseReturnGround >= 1
			&& m_Path.m_fProgress >= m_Path.m_aDistances[m_iCourseReturnGround]
			&& !m_bWater && m_fWaterShare <= 0 && GroundedWheels() >= 2 && (!m_Buoyancy || !m_Buoyancy.IsInWater()))
		{
			ReturnToGroundDriver();
			return;
		}
		float remaining = m_Path.GetLength() - m_Path.m_fProgress;
		if (!m_Path.m_bClosed) remaining = Math.Max(remaining, vector.DistanceXZ(pose[3], m_Path.m_aPoints[m_Path.m_aPoints.Count() - 1]));
		float horizontalSpeed = vector.DistanceXZ(velocity, vector.Zero);
		float stoppingDistance = GetStoppingDistance(horizontalSpeed);
		float heading = Math.Atan2(pose[2][0], pose[2][2]);
		float error = WrapAngle(Math.Atan2(target[0] - pose[3][0], target[2] - pose[3][2]) - heading);
		if (surge > 1)
			error -= Math.Clamp(WrapAngle(Math.Atan2(velocity[0], velocity[2]) - heading), -Math.PI / 2, Math.PI / 2) * m_fWaterShare;
		// A vehicle knocked off the course steers back as hard as it would at the look-ahead
		// distance, rather than easing off as it drifts away.
		float targetDistance = Math.Min(vector.DistanceXZ(target, pose[3]), lookAhead);
		float curvature = 2 * Math.Sin(Math.Clamp(error, -Math.PI / 2, Math.PI / 2)) / Math.Max(2, targetDistance);
		float radius = GetTurnRadius();
		float track = vector.Dot(physics.GetAngularVelocity(), pose[1]) / Math.Max(Math.AbsFloat(surge), 1);
		float steering = Math.Clamp((curvature + m_fWaterShare * 0.5 * (curvature - track)) * radius, -1, 1);
		// A bump or stronger-than-estimated braking can stop us short of the finish.
		if (horizontalSpeed < 0.6 && remaining >= 10) m_Path.m_bBraking = false;
		if (!m_Path.m_bClosed && stopAtEnd && (m_Path.m_bBraking || remaining <= stoppingDistance))
		{
			m_Path.m_bBraking = true;
			if (horizontalSpeed < 0.6 && vector.DistanceXZ(pose[3], m_Path.m_aPoints[m_Path.m_aPoints.Count() - 1]) < 10)
			{
				m_Path.m_bEnded = true;
				m_bArrived = true;
				ApplyInput(0, 0, 1 - m_fWaterShare);
				return;
			}
			// Astern through a turned propeller swings the stern; stop on the current heading.
			float stoppingThrottle;
			if (m_fWaterShare > 0.5)
			{
				if (surge > 0.3) stoppingThrottle = -1;
				else if (surge < -0.3) stoppingThrottle = 1;
			}
			ApplyInput(stoppingThrottle, 0, 1 - m_fWaterShare);
			return;
		}
		float shortfall = speed - surge;
		float throttle = m_fTrim + 0.5 * shortfall;
		if (throttle > 0 && throttle < 1) m_fTrim = Math.Clamp(m_fTrim + shortfall * timeSlice * 0.1, 0, 1);
		float brake = Math.Clamp(-shortfall * 0.5, 0, 1);
		float throttleScale = m_fThrottleScale;
		if (m_bDirectMove)
		{
			throttleScale = 1;
			if (m_fDirectThrottle >= 0)
			{
				throttle = m_fDirectThrottle;
				brake = 0;
			}
			ShiftDirectGear(throttle);
		}
		else if (m_bFullThrottle)
		{
			throttle = 1;
			brake = 0;
		}
		ApplyInput(Math.Clamp(throttle * throttleScale, 0, 1), Math.Clamp(steering * m_fSteeringScale, -1, 1), brake * (1 - m_fWaterShare));
	}

	// Whether a direct move drives on; otherwise its recovery has applied the controls.
	protected bool Recover(float timeSlice)
	{
		bool driving = m_eRecovery == MP_EDirectRecovery.DRIVING || m_eRecovery == MP_EDirectRecovery.RETRY
			|| m_eRecovery == MP_EDirectRecovery.LAST_TRY;
		if (driving && m_Path.m_fProgress >= m_fRecoveryMark + STUCK_METRES)
		{
			if (m_eRecovery != MP_EDirectRecovery.DRIVING) SetRecovery(MP_EDirectRecovery.DRIVING);
			m_fRecoverySeconds = 0;
			m_fRecoveryMark = m_Path.m_fProgress;
			return true;
		}
		m_fRecoverySeconds += timeSlice;
		float duration = 5;
		if (m_eRecovery == MP_EDirectRecovery.RETRY) duration = 10;
		else if (driving) duration = STUCK_SECONDS;
		if (m_eRecovery != MP_EDirectRecovery.LEAVE && m_fRecoverySeconds >= duration)
		{
			// Recovery ends once the vehicle passes the furthest point it reached.
			if (m_eRecovery == MP_EDirectRecovery.DRIVING) m_fRecoveryMark = m_Path.m_fProgress;
			SetRecovery(m_eRecovery + 1);
		}
		if (m_eRecovery == MP_EDirectRecovery.REVERSE) ApplyInput(-1, 0, 0);
		else if (m_eRecovery == MP_EDirectRecovery.PAUSE || m_eRecovery == MP_EDirectRecovery.SETTLE || m_eRecovery == MP_EDirectRecovery.LEAVE)
			ApplyInput(0, 0, 1);
		else return true;
		return false;
	}

	protected void SetRecovery(MP_EDirectRecovery step)
	{
		m_eRecovery = step;
		m_fRecoverySeconds = 0;
		PrintFormat("MP_NAVIGATION vehicle=%1 event=direct_recovery step=%2 progress=%3 position=%4", GetVehicle().GetName(),
			typename.EnumToString(MP_EDirectRecovery, step), m_Path.m_fProgress, GetVehicle().GetOrigin(), level: LogLevel.DEBUG);
	}

	protected float WrapAngle(float angle)
	{
		return Math.Repeat(angle + Math.PI, Math.PI2) - Math.PI;
	}

	protected int GroundedWheels()
	{
		int count;
		for (int wheel = 0; wheel < m_Simulation.WheelCount(); wheel++)
			if (m_Simulation.WheelHasContact(wheel)) count++;
		return count;
	}

	protected void UpdateSurface(float timeSlice)
	{
		bool afloat = m_Buoyancy && m_Buoyancy.IsInWater() && GroundedWheels() < 2;
		if (afloat == m_bWater) m_fModeSeconds = 0;
		else m_fModeSeconds += timeSlice;
		if (m_fModeSeconds >= 1)
		{
			m_bWater = afloat;
			m_fModeSeconds = 0;
		}
		float desired;
		if (m_bWater) desired = 1;
		m_fWaterShare += Math.Clamp(desired - m_fWaterShare, -timeSlice, timeSlice);
	}

	protected bool CanUseGroundDriver() { return true; }

	// Native AI drives the remaining land before or after the water.
	protected bool UsesGroundDriver()
	{
		return !m_bDirectMove && !m_Controls && !m_bUncrewed && !m_bWater && CanUseGroundDriver()
			&& (m_bNativeToEnd || (m_iCourseLastGround >= 1 && m_Path.m_fProgress < m_Path.m_aDistances[m_iCourseLastGround]));
	}

	//! Whether the vehicle's add-on applies navigation input with nobody in the pilot seat.
	protected bool CanDriveUncrewed() { return false; }

	protected float GetLookAheadDistance(float speed)
	{
		return Math.Max(6, speed * m_fLookAhead * Math.Lerp(0.5, 1, m_fWaterShare));
	}

	protected float GetStoppingDistance(float speed)
	{
		float deceleration = Math.Lerp(3, 1.5, m_fWaterShare);
		return speed * speed / (2 * deceleration) + 1;
	}

	protected float GetTurnRadius()
	{
		return m_fTurnRadius * Math.Lerp(0.5, 1, m_fWaterShare);
	}

	protected void WakeVehicle()
	{
		if (GetVehicle().GetPhysics()) GetVehicle().GetPhysics().SetActive(ActiveState.ACTIVE);
	}

	protected void ReleaseInput()
	{
		ApplyInput(0, 0, 0);
	}

	// The seated pilot's controls, for adapters whose own helm reads them.
	protected void ApplyPilotInput(float throttle, float steering, float brake)
	{
		if (!m_Pilot || MP_VehicleCrew.IsPlayer(m_Pilot)) return;
		CharacterControllerComponent controller = CharacterControllerComponent.Cast(m_Pilot.FindComponent(CharacterControllerComponent));
		if (!controller || !controller.GetInputContext()) return;
		CharacterInputContext input = controller.GetInputContext();
		input.SetVehicleThrottle(throttle);
		input.SetVehicleSteering(steering);
		input.SetVehicleBrake(brake);
	}

	protected void ShiftDirectGear(float throttle)
	{
		float now = GetVehicle().GetWorld().GetWorldTime();
		if (now < m_fNextDirectShiftAt || !m_Simulation.EngineIsOn() || GroundedWheels() < 2) return;
		int count = m_Simulation.GearboxForwardGearsCount();
		int index = m_iDirectGear - (m_Simulation.GearboxGearsCount() - count);
		if (count < 2 || index < 0 || index >= count) return;

		if (!m_aForwardRatios)
		{
			m_aForwardRatios = {};
			BaseContainer source = m_Simulation.GetComponentSource(GetVehicle());
			if (source) source = source.GetObject("Simulation");
			if (source) source = source.GetObject("Gearbox");
			if (source) source.Get("Forward", m_aForwardRatios);
		}
		float rpm = m_Simulation.EngineGetRPM();
		float shaftRpm = Math.AbsFloat(m_Simulation.EngineGetRPMFeedback());
		float upshiftRpm = m_Simulation.EngineGetRPMPeakPower();
		if (throttle > 0 && index + 1 < count && Math.Min(rpm, shaftRpm) >= upshiftRpm)
			m_iDirectGear++;
		else if (index > 0 && m_aForwardRatios.Count() == count && m_aForwardRatios[index] > 0
			&& Math.Max(rpm, shaftRpm) < m_Simulation.EngineGetRPMPeakTorque()
			&& shaftRpm * m_aForwardRatios[index - 1] < upshiftRpm * m_aForwardRatios[index])
			m_iDirectGear--;
		else return;

		// Let the drivetrain settle before using RPM from the new gear.
		m_fNextDirectShiftAt = now + 500;
	}

	// A paused pilot's inputs do not reach the controller, including its launch clutch.
	protected void ApplyInput(float throttle, float steering, float brake)
	{
		if (m_bDirectMove) m_vDirectInput = Vector(throttle, steering, brake);
		int neutral = m_Simulation.GearboxGearsCount() - m_Simulation.GearboxForwardGearsCount() - 1;
		int gear = m_Simulation.GetGear();
		int selected = gear;
		if (m_bDirectMove) selected = m_iDirectGear;
		if (throttle > 0 && selected <= neutral) selected = neutral + 1;
		if (throttle < 0 && selected >= neutral) selected = neutral - 1;
		if (m_bDirectMove) m_iDirectGear = selected;
		if (gear != selected) m_Simulation.SetGear(selected);
		m_Simulation.SetThrottle(Math.AbsFloat(throttle));
		m_Simulation.SetClutch(1);
		m_Simulation.SetSteering(steering);
		m_Simulation.SetBreak(brake, false);
	}
}
