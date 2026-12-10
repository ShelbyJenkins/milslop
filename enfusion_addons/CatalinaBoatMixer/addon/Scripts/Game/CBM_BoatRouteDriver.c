enum CBM_EBoatRouteStatus
{
	INACTIVE,
	FOLLOWING,
	PLAYER_CONTROL,
	RETURNING,
	STOPPING_NO_PROGRESS,
	PAUSED_NO_PROGRESS
}

class CBM_BoatRouteDriver : MP_VehicleNavigationDriver
{
	bool m_bDirect;
	protected CBM_HelmComponent m_Helm;
	protected CBM_ShipMotionComponent m_Motion;
	protected float m_fBoatLength;
	protected float m_fBoatBeam;
	protected bool m_bHelmTaken;
	protected bool m_bReturnPaused;
	protected bool m_bReturnStopping;
	protected ref MP_VehiclePath m_ReturnPath;
	protected float m_fReturnDistance;
	protected float m_fReturnBest = float.MAX;
	protected float m_fReturnBestHeading = float.MAX;
	protected float m_fReturnIdle;
	protected bool m_bEngineWasRunning;

	//! Keep the steering target ahead of midships without skipping a whole harbour bend.
	static const float LOOK_AHEAD_LENGTHS = 0.5;
	static const float FULL_RUDDER_ANGLE = 30;
	static const float PIVOT_ANGLE = 60;
	static const float PIVOT_DONE_ANGLE = 10;
	//! Speed along the hull, m/s, to which endpoint braking brings the boat.
	static const float REST_SPEED = 0.05;

	protected ref CBM_BoatRouteState m_State = new CBM_BoatRouteState();

	override bool InitializeVehicle()
	{
		if (!super.InitializeVehicle()) return false;
		IEntity boat = GetVehicle();
		m_Helm = CBM_HelmComponent.Cast(boat.FindComponent(CBM_HelmComponent));
		m_Motion = CBM_ShipMotionComponent.Cast(boat.FindComponent(CBM_ShipMotionComponent));
		if (!m_Helm || !m_Helm.RegisterNavigation(this)) return false;
		vector mins, maxs;
		boat.GetBounds(mins, maxs);
		m_fBoatLength = maxs[2] - mins[2];
		m_fBoatBeam = maxs[0] - mins[0];
		m_State.LiveResponse = true;
		return true;
	}

	override void Shutdown()
	{
		super.Shutdown();
		m_ReturnPath = null;
		m_bReturnPaused = false;
		m_bReturnStopping = false;
		m_bHelmTaken = false;
		if (m_Helm) m_Helm.UnregisterNavigation(this);
	}

	override bool IsFollowingPath()
	{
		return super.IsFollowingPath() && !m_bHelmTaken && !m_bReturnPaused && !m_ReturnPath;
	}

	override bool IsWaitingForPilot()
	{
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetVehicle());
		if (!seat || !MP_VehicleCrew.IsPlayer(seat.GetOccupant())) return false;
		m_bHelmTaken = true;
		return true;
	}

	bool IsRoutePaused() { return m_bReturnPaused; }

	CBM_EBoatRouteStatus GetRouteStatus()
	{
		if (!m_bDriving || m_Controls || !m_Path || m_Path.m_bEnded) return CBM_EBoatRouteStatus.INACTIVE;
		if (m_bHelmTaken) return CBM_EBoatRouteStatus.PLAYER_CONTROL;
		if (!m_bDirect)
		{
			if (m_bReturnPaused) return CBM_EBoatRouteStatus.PAUSED_NO_PROGRESS;
			if (m_bReturnStopping) return CBM_EBoatRouteStatus.STOPPING_NO_PROGRESS;
			if (m_ReturnPath) return CBM_EBoatRouteStatus.RETURNING;
		}
		return CBM_EBoatRouteStatus.FOLLOWING;
	}

	// Keep the execution and its clock alive while native player controls own the helm.
	protected bool UpdateHelmHandoff()
	{
		if (!m_bDriving) return false;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetVehicle());
		if (seat && MP_VehicleCrew.IsPlayer(seat.GetOccupant()))
		{
			if (!m_bHelmTaken)
			{
				m_bHelmTaken = true;
				if (m_bLockedControls) m_Controller.LockPilotControls(false);
				m_bLockedControls = false;
				m_Helm.ReleaseHelm();
			}
			return false;
		}
		// A spawn-on-start AI pilot can board after navigation starts uncrewed.
		bool pilotBoarded = m_bUncrewed && seat && MP_VehicleCrew.IsConscious(seat.GetOccupant());
		if (m_bHelmTaken || pilotBoarded)
		{
			m_Pilot = null;
			m_Group = null;
			if (seat) m_Pilot = seat.GetOccupant();
			if (m_Pilot)
			{
				AIControlComponent control = AIControlComponent.Cast(m_Pilot.FindComponent(AIControlComponent));
				if (control && control.GetControlAIAgent()) m_Group = SCR_AIGroup.Cast(control.GetControlAIAgent().GetParentGroup());
				MP_VehicleAI.PauseDriver(m_Pilot, m_Group);
			}
			m_bUncrewed = !m_Pilot;
			m_bStarted = false;
			if (!m_bHelmTaken) return true;
			m_bHelmTaken = false;
			m_bReturnPaused = false;
			m_bReturnStopping = false;
			if (!m_Controls && !m_bDirect) PlanReturn();
		}
		return true;
	}

	override void Update(float timeSlice)
	{
		if (!UpdateHelmHandoff()) return;
		super.Update(timeSlice);
	}

	override void Drive(float timeSlice)
	{
		if (!UpdateHelmHandoff()) return;
		if (!m_bDirect && m_bReturnPaused && MP_VehicleCrew.IsAlive(GetVehicle()))
		{
			ApplyInput(0, 0, 0);
			return;
		}
		super.Drive(timeSlice);
	}

	override protected bool CanUseGroundDriver()
	{
		return !m_Helm;
	}

	override protected bool CanDriveUncrewed()
	{
		// The helm takes server orders with nobody in the captain's seat.
		return m_Helm != null;
	}

	override protected float GetLookAheadDistance(float speed)
	{
		if (m_Helm)
			return Math.Max(m_fBoatLength * LOOK_AHEAD_LENGTHS, speed * m_fLookAhead);
		return super.GetLookAheadDistance(speed);
	}

	// Forecast states retain the authored model; only the running driver uses helm measurements.
	static float CruiseSpeed(CBM_HelmComponent helm, CBM_BoatRouteState state, float throttle)
	{
		float authored = helm.GetAuthoredSpeed(throttle);
		float top = helm.GetAuthoredSpeed(1);
		if (!state.LiveResponse || top <= 0 || helm.GetDrag() <= 0) return authored;
		return authored * Math.Clamp(helm.GetTopSpeed() / top, 0, 1);
	}

	static float StoppingDistance(CBM_HelmComponent helm, CBM_BoatRouteState state, float targetSpeed = 0)
	{
		if (state.LiveResponse && helm.GetDrag() > 0)
			return helm.GetStoppingDistance(Math.Max(state.Surge, 0), Math.Max(targetSpeed, REST_SPEED));
		return helm.GetRouteStoppingDistance(state, targetSpeed);
	}

	static float TurnRadius(CBM_HelmComponent helm, CBM_BoatRouteState state, float speed, float throttle)
	{
		if (state.LiveResponse && throttle > 0 && state.Surge >= CBM_HelmComponent.TURN_MIN_SPEED)
		{
			float measured = helm.GetTurnRadius();
			if (measured > 0) return measured;
		}
		return helm.GetEstimatedTurnRadius(speed * 3.6, throttle);
	}

	static float PlannedThrottle(MP_VehiclePath path, CBM_HelmComponent helm, CBM_BoatRouteState state, float seconds)
	{
		float speed = Math.Max(state.Surge, 0);
		float throttle = path.ThrottleAtProgress();
		if (path.m_aThrottles.Count() != path.m_aPoints.Count())
		{
			float low;
			float high = 1;
			for (int sample = 0; sample < 12; sample++)
			{
				float middle = (low + high) * 0.5;
				if (CruiseSpeed(helm, state, middle) * 3.6 < path.m_fSpeed) low = middle;
				else high = middle;
			}
			throttle = (low + high) * 0.5;
		}
		if (path.m_iSlowPoint >= 0 && path.m_fProgress >= path.m_fSlowDistance) path.m_iSlowPoint = -1;
		if (path.m_iSlowPoint >= 0) throttle = Math.Min(throttle, path.m_aThrottles[path.m_iSlowPoint]);
		float checkedThrottle = -1;
		float braking;
		for (int i = 1; i < path.m_aThrottles.Count(); i++)
		{
			float remaining = path.m_aDistances[i] - path.m_fProgress;
			if (path.m_bClosed) remaining = Math.Repeat(remaining, path.GetLength());
			float next = path.m_aThrottles[i];
			if (remaining <= 0 || next <= 0 || next >= throttle) continue;
			// Rounded corners repeat the same command; the vessel state is fixed during this scan.
			if (next != checkedThrottle)
			{
				braking = StoppingDistance(helm, state, CruiseSpeed(helm, state, next));
				checkedThrottle = next;
			}
			if (braking <= 0 || remaining > braking + speed * seconds) continue;
			path.m_iSlowPoint = i;
			path.m_fSlowDistance = path.m_fProgress + remaining;
			throttle = next;
		}
		if (throttle > 0 && throttle < 1)
		{
			float target = CruiseSpeed(helm, state, throttle);
			if (speed > target + Math.Max(0.1, target * 0.025)) return -1;
		}
		return throttle;
	}

	override protected void WakeVehicle()
	{
		if (m_Motion) m_Motion.Wake();
		else super.WakeVehicle();
	}

	override protected void ReleaseInput()
	{
		super.ReleaseInput();
		if (m_Helm) m_Helm.ReleaseHelm();
	}

	override protected void ApplyInput(float throttle, float steering, float brake)
	{
		if (!m_Helm)
		{
			super.ApplyInput(throttle, steering, brake);
			return;
		}
		ApplyPilotInput(Math.AbsFloat(throttle), steering, 0);
		m_Helm.SetThrottle(throttle);
		m_Helm.SetRudder(steering);
	}

	override protected bool StartDriving(IEntity pilot, SCR_AIGroup group)
	{
		m_State.Pivoting = false;
		m_State.Manoeuvring = false;
		bool started = super.StartDriving(pilot, group);
		if (started) m_bEngineWasRunning = m_Controller.IsEngineOn();
		return started;
	}

	protected vector RouteDirection(float distance)
	{
		return (m_Path.PointAt(Math.Min(m_Path.GetLength(), distance + 1)) - m_Path.PointAt(Math.Max(0, distance - 1))).Normalized();
	}

	protected void RejoinRoute(float distance)
	{
		if (m_Path.m_bClosed && m_Path.m_fProgress >= 0)
		{
			// Take the lap nearest the last progress, across the seam either way. Before the first lap
			// ends, a point just behind the seam rejoins at the start rather than a lap on.
			float length = m_Path.GetLength();
			distance += m_Path.m_fProgress - Math.Repeat(m_Path.m_fProgress, length);
			if (distance - m_Path.m_fProgress > length * 0.5)
			{
				if (distance >= length) distance -= length;
				else if (length - distance <= GetLookAheadDistance(0)) distance = 0;
			}
			else if (m_Path.m_fProgress - distance > length * 0.5) distance += length;
		}
		m_Path.m_fProgress = distance;
		m_Path.m_bBraking = false;
		m_Path.m_iSlowPoint = -1;
		m_ReturnPath = null;
	}

	static float ChooseReturnDistance(MP_VehiclePath path, vector start, float heading, float radius)
	{
		float nearest = path.DistanceAtPosition(start);
		float selected = nearest;
		float approach = float.MAX;
		bool fits;
		// Prefer room for a forward turning arc. This estimates handling, not obstacle clearance.
		for (int sample = -1; sample <= 32; sample++)
		{
			float along = nearest;
			if (sample >= 0) along = path.GetLength() * sample / 32;
			vector target = path.PointAt(along);
			float distance = vector.DistanceXZ(start, target);
			float bearing = Math.Atan2(target[0] - start[0], target[2] - start[2]);
			vector direction = path.PointAt(Math.Min(path.GetLength(), along + 1)) - path.PointAt(Math.Max(0, along - 1));
			float routeHeading = Math.Atan2(direction[0], direction[2]);
			float turn = Math.AbsFloat(Math.Repeat(bearing - heading + Math.PI, Math.PI2) - Math.PI);
			float join = Math.AbsFloat(Math.Repeat(routeHeading - bearing + Math.PI, Math.PI2) - Math.PI);
			bool candidateFits = turn < Math.PI / 2 && distance >= 2 * radius * Math.Sin(turn);
			float cost = distance + radius * (turn + join);
			if (fits && !candidateFits) continue;
			if (fits == candidateFits && cost >= approach) continue;
			fits = candidateFits;
			approach = cost;
			selected = along;
		}
		return selected;
	}

	protected void PlanReturn()
	{
		if (!m_Path || m_Path.m_aPoints.Count() < 2 || m_Path.m_bEnded) return;
		vector start = GetVehicle().GetOrigin();
		float nearest = m_Path.DistanceAtPosition(start);
		if (vector.DistanceXZ(start, m_Path.PointAt(nearest)) <= Math.Max(3, m_fBoatBeam * 0.5))
		{
			RejoinRoute(nearest);
			return;
		}
		vector pose[4];
		GetVehicle().GetWorldTransform(pose);
		vector velocity = GetVehicle().GetPhysics().GetVelocity();
		m_State.Surge = vector.DotXZ(velocity, pose[2]);
		float heading = Math.Atan2(pose[2][0], pose[2][2]);
		float radius = Math.Max(m_fBoatLength * 0.5, TurnRadius(m_Helm, m_State, vector.DistanceXZ(velocity, vector.Zero), 0.5));
		m_fReturnDistance = ChooseReturnDistance(m_Path, start, heading, radius);
		vector goal = m_Path.PointAt(m_fReturnDistance);
		goal[1] = start[1];
		m_ReturnPath = new MP_VehiclePath();
		m_ReturnPath.SetPoints({start, goal});
		m_ReturnPath.m_fSpeed = Math.Min(m_Path.SpeedAtProgress(), CruiseSpeed(m_Helm, m_State, 0.5) * 3.6);
		m_fReturnBest = float.MAX;
		m_fReturnBestHeading = float.MAX;
		m_fReturnIdle = 0;
		m_bReturnStopping = vector.DistanceXZ(start, goal) < 1;
		m_State.Pivoting = false;
		m_State.Manoeuvring = false;
	}

	protected vector ReturnOrders(float timeSlice, float lookAhead)
	{
		float nearest = m_Path.DistanceAtPosition(m_State.Position);
		vector forward = Vector(Math.Sin(m_State.Heading), 0, Math.Cos(m_State.Heading));
		float crossTrack = vector.DistanceXZ(m_State.Position, m_Path.PointAt(nearest));
		bool aligned = crossTrack <= Math.Max(3, m_fBoatBeam * 0.5) && vector.DotXZ(forward, RouteDirection(nearest)) > 0.5;
		bool stoppedNear = crossTrack <= Math.Max(3, m_fBoatBeam) && Math.AbsFloat(m_State.Surge) <= REST_SPEED;
		if (!m_bReturnStopping && (aligned || stoppedNear))
		{
			RejoinRoute(nearest);
			return vector.Zero;
		}
		vector goal = m_ReturnPath.m_aPoints[m_ReturnPath.m_aPoints.Count() - 1];
		float distance = vector.DistanceXZ(m_State.Position, goal);
		float error = Math.AbsFloat(Math.Repeat(Math.Atan2(goal[0] - m_State.Position[0], goal[2] - m_State.Position[2]) - m_State.Heading + Math.PI, Math.PI2) - Math.PI);
		// A large hull can initially drift farther away while turning toward its approach.
		if (distance < m_fReturnBest - 1 || error < m_fReturnBestHeading - Math.DEG2RAD)
		{
			m_fReturnBest = Math.Min(m_fReturnBest, distance);
			m_fReturnBestHeading = Math.Min(m_fReturnBestHeading, error);
			m_fReturnIdle = 0;
		}
		else if (m_Controller.IsEngineOn()) m_fReturnIdle += timeSlice;
		else m_fReturnIdle = 0;
		if (m_fReturnIdle >= 60) m_bReturnStopping = true;
		if (m_bReturnStopping)
		{
			if (m_State.Surge > REST_SPEED) return Vector(-1, 0, 0);
			if (m_State.Surge < -REST_SPEED) return Vector(1, 0, 0);
			if (Math.AbsFloat(m_State.Surge) <= REST_SPEED)
			{
				m_bReturnPaused = true;
				PrintFormat("MP_NAVIGATION boat=%1 event=return_paused reason=no_progress distance=%2", GetVehicle().GetName(), distance, level: LogLevel.DEBUG);
			}
			return vector.Zero;
		}
		// Astern cannot cancel sideways drift; resume steering once forward braking is done.
		if (m_ReturnPath.m_bBraking && Math.AbsFloat(m_State.Surge) <= REST_SPEED) m_ReturnPath.m_bEnded = true;
		if (m_ReturnPath.m_bEnded)
		{
			if (distance <= Math.Max(3, m_fBoatBeam * 0.5))
			{
				RejoinRoute(m_fReturnDistance);
			}
			else
			{
				m_ReturnPath.SetPoints({m_State.Position, goal});
				m_ReturnPath.m_fProgress = -1;
				m_ReturnPath.m_bEnded = false;
				m_ReturnPath.m_bBraking = false;
			}
			return vector.Zero;
		}
		// A return approaches one point from off-course; projection onto its old line can
		// reach the endpoint while the hull is still far to its side.
		m_ReturnPath.SetPoints({m_State.Position, goal});
		m_ReturnPath.m_fProgress = 0;
		m_ReturnPath.m_fSpeed = Math.Min(m_Path.SpeedAtProgress(), CruiseSpeed(m_Helm, m_State, 0.5) * 3.6);
		return Orders(m_ReturnPath, m_Helm, m_State, lookAhead, true, false);
	}

	override bool SetEngineRunning(bool running)
	{
		if (!InitializeVehicle()) return false;
		BaseCompartmentSlot seat = MP_VehicleCrew.PilotSeat(GetVehicle());
		if (seat && MP_VehicleCrew.IsPlayer(seat.GetOccupant())) return true;
		bool ready = true;
		if (running) ready = m_Helm.StartEngine();
		else m_Helm.StopEngine();
		if (!m_bDriving) m_Helm.ReleaseHelm();
		return ready;
	}

	override protected void FollowCourse(float timeSlice)
	{
		if (!m_Helm) { super.FollowCourse(timeSlice); return; }
		IEntity boat = m_Helm.GetOwner();
		vector pose[4];
		boat.GetWorldTransform(pose);
		m_State.Position = pose[3];
		m_State.Heading = Math.Atan2(pose[2][0], pose[2][2]);
		bool ended = m_Path.m_bEnded;
		vector order;
		if (m_bDirect) order = DirectOrders(m_Path, m_State, m_bStopAtEnd, Math.Max(3, m_fBoatLength * 0.5));
		else
		{
			vector velocity = boat.GetPhysics().GetVelocity();
			m_State.Surge = vector.DotXZ(velocity, pose[2]);
			m_State.Sway = vector.DotXZ(velocity, pose[0]);
			m_State.Yaw = vector.Dot(boat.GetPhysics().GetAngularVelocity(), pose[1]);
			m_Helm.ReadRoutePropulsion(m_State);
			float lookAhead = GetLookAheadDistance(vector.DistanceXZ(velocity, vector.Zero));
			bool engine = m_Controller.IsEngineOn();
			float crossTrack = vector.DistanceXZ(m_State.Position, m_Path.PointAt(m_Path.DistanceAtPosition(m_State.Position)));
			if (!m_Path.m_bEnded && ((!m_ReturnPath && crossTrack > lookAhead) || (engine && !m_bEngineWasRunning && crossTrack > Math.Max(3, m_fBoatBeam * 0.5)))) PlanReturn();
			m_bEngineWasRunning = engine;
			if (m_ReturnPath)
			{
				vector returning = ReturnOrders(timeSlice, lookAhead);
				ApplyInput(returning[0], returning[1], 0);
				return;
			}
			order = Orders(m_Path, m_Helm, m_State, lookAhead, m_bStopAtEnd);
		}
		ApplyInput(order[0], order[1], 0);
		if (ended || !m_Path.m_bEnded) return;
		float fromEnd = vector.DistanceXZ(pose[3], m_Path.m_aPoints[m_Path.m_aPoints.Count() - 1]);
		m_bArrived = fromEnd <= Math.Max(3, m_fBoatLength * 0.5);
		if (!m_bArrived) PrintFormat("MotorPool navigation: %1 stopped %2 m from the end of %3, outside the endpoint tolerance; arrival events will not run", boat.GetName(), fromEnd, m_Path.m_sPath, level: LogLevel.WARNING);
	}

	// Direct steering deliberately uses only the next waypoint and its authored throttle.
	static vector DirectOrders(MP_VehiclePath path, MP_VehicleRouteState state, bool stopAtEnd, float reach)
	{
		stopAtEnd = stopAtEnd && !path.m_bClosed;
		if (path.m_bEnded) return vector.Zero;
		if (path.m_fProgress < 0) path.Join(state.Position);
		path.Advance(state.Position, reach * 2);
		int last = path.m_aPoints.Count() - 1;
		int next = Math.Min(last, path.SegmentAt(path.m_fProgress) + 1);
		if (next < last && vector.DistanceXZ(state.Position, path.m_aPoints[next]) <= reach)
		{
			path.m_fProgress = path.m_aDistances[next];
			next++;
		}
		if (stopAtEnd && next == last && vector.DistanceXZ(state.Position, path.m_aPoints[last]) <= reach)
		{
			path.m_fProgress = path.GetLength();
			path.m_bEnded = true;
			return vector.Zero;
		}
		vector target = path.m_aPoints[next];
		if (!stopAtEnd && path.m_fProgress >= path.GetLength()) target = path.TargetAhead(state.Position, reach, false);
		float error = Math.Repeat(Math.Atan2(target[0] - state.Position[0], target[2] - state.Position[2]) - state.Heading + Math.PI, Math.PI2) - Math.PI;
		return Vector(path.ThrottleAtProgress(), Math.Clamp(error / (FULL_RUDDER_ANGLE * Math.DEG2RAD), -1, 1), 0);
	}

	//! Astern thrust turns the hull against the water on the rudders, so the helm's estimate of which wins sets the sign.
	protected static float AsternRudder(CBM_HelmComponent helm, CBM_BoatRouteState state, float speed, float curvature)
	{
		float rate = helm.GetEstimatedTurnRate(speed * 3.6, -1, 1, state.Surge, Math.AbsFloat(state.Power));
		if (Math.AbsFloat(rate) < 0.0001) return 0;
		return Math.Clamp(curvature * speed / rate, -1, 1);
	}

	//! Both the real ship and the forecast choose controls from this same motion state.
	static vector Orders(MP_VehiclePath path, CBM_HelmComponent helm, CBM_BoatRouteState state, float lookAhead, bool stopAtEnd, bool allowPivot = true)
	{
		if (path.m_bEnded) return vector.Zero;
		if (path.m_fProgress < 0) path.Join(state.Position);
		path.Advance(state.Position, lookAhead * 2);
		path.m_fSpeed = path.SpeedAtProgress();
		bool braking = stopAtEnd && !path.m_bClosed && (path.m_bBraking || path.GetLength() - path.m_fProgress <= StoppingDistance(helm, state));
		// A stopping ship holds its line, even run past the endpoint, instead of turning back to the point.
		bool clamp = stopAtEnd && !braking;
		vector target = path.TargetAhead(state.Position, lookAhead, clamp);
		float error = Math.Repeat(Math.Atan2(target[0] - state.Position[0], target[2] - state.Position[2]) - state.Heading + Math.PI, Math.PI2) - Math.PI;
		float throttle = -1;
		if (braking)
		{
			path.m_bBraking = true;
			state.Pivoting = false;
			if (state.Surge <= REST_SPEED)
			{
				if (state.Surge * state.Surge + state.Sway * state.Sway <= 0.04) path.m_bEnded = true;
				return vector.Zero;
			}
		}
		else
		{
			throttle = PlannedThrottle(path, helm, state, lookAhead / Math.Max(1, Math.Sqrt(state.Surge * state.Surge + state.Sway * state.Sway)));
			if (!allowPivot || !helm.CanPivot()) state.Pivoting = false;
			else if (state.Pivoting) state.Pivoting = Math.AbsFloat(error) * Math.RAD2DEG > PIVOT_DONE_ANGLE;
			else state.Pivoting = Math.AbsFloat(error) * Math.RAD2DEG > PIVOT_ANGLE && Math.AbsFloat(state.Surge) < CBM_HelmComponent.TURN_MIN_SPEED;
			if (state.Pivoting)
			{
				if (error < 0) return Vector(0, -1, 0);
				return Vector(0, 1, 0);
			}
		}
		float speed = Math.Sqrt(state.Surge * state.Surge + state.Sway * state.Sway);
		// Aim from where existing momentum carries the hull during its yaw response.
		float response = helm.GetPreviewTurnResponse(speed, state.Yaw);
		float heading = state.Heading + state.Yaw * response;
		vector position = state.Position;
		if (Math.AbsFloat(state.Yaw) > 0.00001)
		{
			position += Vector(Math.Cos(state.Heading) - Math.Cos(heading), 0, Math.Sin(heading) - Math.Sin(state.Heading)) * (state.Surge / state.Yaw);
			position += Vector(Math.Sin(heading) - Math.Sin(state.Heading), 0, Math.Cos(heading) - Math.Cos(state.Heading)) * (state.Sway / state.Yaw);
		}
		else position += Vector(Math.Sin(heading) * state.Surge + Math.Cos(heading) * state.Sway, 0, Math.Cos(heading) * state.Surge - Math.Sin(heading) * state.Sway) * response;
		float progress = path.m_fProgress + speed * response;
		target = path.PointAhead(progress + lookAhead, clamp);
		error = Math.Repeat(Math.Atan2(target[0] - position[0], target[2] - position[2]) - heading + Math.PI, Math.PI2) - Math.PI;
		float curve = path.CurvatureAt(progress, lookAhead * 0.5);
		error -= Math.Clamp(helm.GetPreviewDriftAngle(state.Surge, curve * speed, throttle), -FULL_RUDDER_ANGLE * Math.DEG2RAD, FULL_RUDDER_ANGLE * Math.DEG2RAD);
		float arc = 2 * Math.Sin(Math.Clamp(error, -Math.PI / 2, Math.PI / 2)) / lookAhead;
		if (throttle < 0) return Vector(-1, AsternRudder(helm, state, speed, arc), 0);
		float radius = TurnRadius(helm, state, speed, throttle);
		if (radius <= 0) radius = lookAhead / (2 * Math.Sin(FULL_RUDDER_ANGLE * Math.DEG2RAD));
		float asked = arc;
		// Alternate ahead and differential thrust to hold cruise speed through a tight pod turn.
		if (throttle > 0 && throttle < 1 && allowPivot && helm.CanPivot())
		{
			float demand = Math.AbsFloat(arc * radius);
			if (demand > 1) state.Manoeuvring = true;
			else if (demand < 0.7) state.Manoeuvring = false;
			if (state.Manoeuvring)
			{
				float cruise = CruiseSpeed(helm, state, throttle);
				float margin = Math.Max(0.03, cruise * 0.02);
				if (state.Surge < cruise - margin) state.PoweringTurn = true;
				else if (state.Surge > cruise + margin) state.PoweringTurn = false;
				throttle = 0;
				if (state.PoweringTurn) throttle = 1;
				radius = TurnRadius(helm, state, speed, throttle);
			}
		}
		else state.Manoeuvring = false;
		if (!state.Manoeuvring && throttle > 0 && throttle < 1)
		{
			// Close the speed loop so uncertain partial-throttle RPM does not strand a slow leg.
			float cruiseSpeed = CruiseSpeed(helm, state, throttle);
			throttle = Math.Clamp(throttle + (cruiseSpeed - state.Surge) / Math.Max(cruiseSpeed, 0.1), throttle, 1);
			radius = TurnRadius(helm, state, speed, throttle);
			if (radius <= 0) radius = lookAhead;
		}
		return Vector(throttle, Math.Clamp(asked * radius, -1, 1), 0);
	}

	static bool Predict(MP_VehiclePath path, CBM_HelmComponent helm, CBM_BoatRouteState state, float seconds, float lookAhead, bool stopAtEnd)
	{
		vector order = Orders(path, helm, state, lookAhead, stopAtEnd);
		if (path.m_bEnded) return false;
		float speed = Math.Sqrt(state.Surge * state.Surge + state.Sway * state.Sway);
		helm.AdvanceRoutePropulsion(state, order[0], seconds);
		vector dynamics = helm.GetAuthoredPreviewDynamics(order[0], order[1], state.Surge, Math.AbsFloat(state.Power));
		float yaw = helm.GetEstimatedTurnRate(speed * 3.6, order[0], order[1], state.Surge, Math.AbsFloat(state.Power));
		float response = helm.GetPreviewTurnResponse(speed, yaw);
		float nextYaw = Math.Lerp(state.Yaw, yaw, seconds / (response + seconds));
		vector lateral = helm.GetPreviewLateralDynamics(state.Surge, order[0], order[1], Math.AbsFloat(state.Power));
		float forward = state.Surge + (dynamics[0] + nextYaw * state.Sway) * seconds;
		float forwardLinear = 1 + seconds * dynamics[2];
		float surge = 2 * Math.AbsFloat(forward) / (Math.Sqrt(forwardLinear * forwardLinear + 4 * seconds * dynamics[1] * Math.AbsFloat(forward)) + forwardLinear);
		if (forward < 0) surge = -surge;
		float sideways = state.Sway + (lateral[0] - nextYaw * state.Surge) * seconds;
		float sideLinear = 1 + seconds * lateral[2];
		float sway = 2 * Math.AbsFloat(sideways) / (Math.Sqrt(sideLinear * sideLinear + 4 * seconds * lateral[1] * Math.AbsFloat(sideways)) + sideLinear);
		if (sideways < 0) sway = -sway;
		float turn = (state.Yaw + nextYaw) * 0.5 * seconds;
		float middle = state.Heading + turn * 0.5;
		state.Position += Vector(Math.Sin(middle), 0, Math.Cos(middle)) * ((state.Surge + surge) * 0.5 * seconds);
		state.Position += Vector(Math.Cos(middle), 0, -Math.Sin(middle)) * ((state.Sway + sway) * 0.5 * seconds);
		state.Heading += turn;
		state.Surge = surge;
		state.Sway = sway;
		state.Yaw = nextYaw;
		state.Seconds += seconds;
		return Math.AbsFloat(surge) > 0.001 || Math.AbsFloat(sway) > 0.001 || Math.AbsFloat(nextYaw) > 0.0001 || order[0] != 0 || (helm.CanPivot() && order[1] != 0);
	}
}

//! Propulsion history belongs to the forecast, not the editor entity's live helm.
class CBM_BoatRouteState : MP_VehicleRouteState
{
	bool LiveResponse;
	float Revs;
	float FullRevs;
	float Spin;
	float Power;
	//! The share of the tune's thrust the engine's damage leaves; a forecast's ship is healthy.
	float Thrust = 1;
}
