// A field's lift and shove act between native physics steps, but a native car
// or helicopter correction replays the driver's recent moves without them. The
// replay misses again and the next correction follows once its cooldown ends.
// While a field can reach a vehicle that a client drives, the server widens that
// vehicle's correction limits and gives its copy the state the driver reported
// for each move the server replays, so the copies agree when the limits return.
modded class Vehicle
{
	protected static const float LLG_FOLLOW_MS = 1000;
	// Without a usable report for this long, native corrections bring the copies together.
	protected static const float LLG_STALE_MS = 500;
	// A report farther than this from the server's copy is not a nearby driver's.
	protected static const float LLG_FOLLOW_METRES = 10;
	// Move number, steering, throttle, brake, position, rotation, velocity and angular velocity.
	protected static const int LLG_REPORT_SIZE = 17;
	protected static const int LLG_REPORTS_KEPT = 16;
	protected static const float LLG_UNLIMITED = 100000;
	protected static ref array<Vehicle> s_aLLGFollowed;
	// Driver's physics steps, one native move each.
	protected static int s_iLLGStep;
	protected bool m_bLLGFollowed;
	protected float m_fLLGFollowSince;
	protected float m_fLLGFollowUntil;
	protected float m_fLLGHeardAt;
	// Server: the reported move its copy stands at, or -1, the newest move reported,
	// and the inputs it last replayed.
	protected int m_iLLGMove = -1;
	protected int m_iLLGNewest = -1;
	protected vector m_vLLGInputs;
	protected ref array<float> m_aLLGReports;

	//! Server and driver: a field may push this vehicle soon. The hold outlasts the last call by followMs.
	void LLG_FieldNear(float followMs = LLG_FOLLOW_MS)
	{
		RplComponent rpl = RplComponent.Cast(FindComponent(RplComponent));
		// Only a vehicle that a client simulates receives corrections.
		if (!rpl || !(rpl.IsOwnerProxy() || (rpl.Role() == RplRole.Authority && !rpl.IsOwner())))
			return;
		if (!FindComponent(NwkCarMovementComponent) && !FindComponent(NwkHeliMovementComponent))
			return;
		float now = GetWorld().GetWorldTime();
		if (!m_bLLGFollowed)
		{
			m_bLLGFollowed = true;
			m_fLLGFollowSince = now;
			if (!s_aLLGFollowed)
				s_aLLGFollowed = {};
			s_aLLGFollowed.Insert(this);
		}
		m_fLLGFollowUntil = Math.Max(m_fLLGFollowUntil, now + followMs);
		// The server can check the driver's next move before the next step.
		LLG_StepFollow(now);
	}

	//! Before each physics step: the server sets correction limits.
	static void LLG_StepFollowedVehicles(World world)
	{
		if (!s_aLLGFollowed)
			return;
		float now = world.GetWorldTime();
		for (int index = s_aLLGFollowed.Count() - 1; index >= 0; index--)
		{
			Vehicle vehicle = s_aLLGFollowed[index];
			if (vehicle && vehicle.GetWorld() != world)
				continue;
			if (!vehicle || !vehicle.LLG_StepFollow(now))
				s_aLLGFollowed.Remove(index);
		}
	}

	//! After each physics step: the driver reports its move, and the server's copy takes
	//! the reported state of the move it replayed.
	static void LLG_FinishFollowedSteps(World world)
	{
		s_iLLGStep++;
		if (!s_aLLGFollowed)
			return;
		foreach (Vehicle vehicle : s_aLLGFollowed)
		{
			if (!vehicle || vehicle.GetWorld() != world)
				continue;
			RplComponent rpl = RplComponent.Cast(vehicle.FindComponent(RplComponent));
			if (rpl.Role() == RplRole.Authority)
				vehicle.LLG_TakeReport();
			else if (vehicle.m_bLLGFollowed && rpl.IsOwnerProxy())
				vehicle.LLG_Report();
		}
	}

	protected bool LLG_StepFollow(float now)
	{
		m_bLLGFollowed = now < m_fLLGFollowUntil;
		RplComponent rpl = RplComponent.Cast(FindComponent(RplComponent));
		if (rpl.Role() == RplRole.Authority)
			LLG_SetCorrected(!m_bLLGFollowed || now - Math.Max(m_fLLGFollowSince, m_fLLGHeardAt) >= LLG_STALE_MS);
		if (!m_bLLGFollowed)
		{
			m_iLLGMove = -1;
			m_iLLGNewest = -1;
			m_aLLGReports = null;
		}
		return m_bLLGFollowed;
	}

	// No allowance getter exists; these are the native car and helicopter defaults.
	protected void LLG_SetCorrected(bool corrected)
	{
		float distance = LLG_UNLIMITED;
		float angle = LLG_UNLIMITED;
		float speed = LLG_UNLIMITED;
		float turn = LLG_UNLIMITED;
		if (corrected)
		{
			distance = 300;
			angle = 0.003;
			speed = 0.3;
			turn = 0.25;
		}
		NwkCarMovementComponent car = NwkCarMovementComponent.Cast(FindComponent(NwkCarMovementComponent));
		if (car)
			car.SetAllowance(corrected, distance, angle, speed, turn);
		NwkHeliMovementComponent helicopter = NwkHeliMovementComponent.Cast(FindComponent(NwkHeliMovementComponent));
		if (helicopter)
			helicopter.SetAllowance(corrected, distance, angle, speed, turn);
	}

	//! Steering, throttle and brake of the move just simulated; helicopters expose none.
	protected vector LLG_Inputs()
	{
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(FindComponent(VehicleWheeledSimulation));
		if (!simulation)
			return vector.Zero;
		return Vector(simulation.GetSteering(), simulation.GetThrottle(), simulation.GetBrake());
	}

	protected void LLG_Report()
	{
		Physics physics = GetPhysics();
		if (!physics)
			return;
		vector pose[4], basis[3];
		physics.GetWorldTransform(pose);
		for (int row = 0; row < 3; row++)
			basis[row] = pose[row];
		float rotation[4];
		Math3D.MatrixToQuat(basis, rotation);
		vector inputs = LLG_Inputs();
		vector origin = pose[3];
		vector velocity = physics.GetVelocity();
		vector turn = physics.GetAngularVelocity();
		array<float> report = {s_iLLGStep};
		for (int input = 0; input < 3; input++)
			report.Insert(inputs[input]);
		for (int axis = 0; axis < 3; axis++)
			report.Insert(origin[axis]);
		for (int part = 0; part < 4; part++)
			report.Insert(rotation[part]);
		for (int linear = 0; linear < 3; linear++)
			report.Insert(velocity[linear]);
		for (int angular = 0; angular < 3; angular++)
			report.Insert(turn[angular]);
		Rpc(LLG_RpcReport, report);
	}

	[RplRpc(RplChannel.Unreliable, RplRcver.Server)]
	protected void LLG_RpcReport(array<float> report)
	{
		if (!report || report.Count() != LLG_REPORT_SIZE)
			return;
		if (!m_aLLGReports)
			m_aLLGReports = {};
		m_aLLGReports.InsertAll(report);
		while (m_aLLGReports.Count() > LLG_REPORTS_KEPT * LLG_REPORT_SIZE)
			m_aLLGReports.RemoveOrdered(0);
		m_iLLGNewest = Math.Max(m_iLLGNewest, report[0]);
	}

	protected void LLG_TakeReport()
	{
		Physics physics = GetPhysics();
		if (!m_aLLGReports || !physics)
			return;
		vector pose[4];
		physics.GetWorldTransform(pose);
		vector inputs = LLG_Inputs();
		bool inputsChanged = vector.DistanceSq(inputs, m_vLLGInputs) > 0;
		m_vLLGInputs = inputs;
		// The server replays one move per step once the move arrives.
		int move = m_iLLGMove + 1;
		if (m_iLLGMove < 0 || Math.AbsInt(move - m_iLLGNewest) > LLG_REPORTS_KEPT)
		{
			// Start from the reported state nearest the server's copy.
			float nearest = LLG_FOLLOW_METRES;
			move = -1;
			for (int start = 0; start < m_aLLGReports.Count(); start += LLG_REPORT_SIZE)
			{
				float gap = vector.Distance(pose[3], LLG_ReportVector(start + 4));
				if (gap <= nearest)
				{
					nearest = gap;
					move = m_aLLGReports[start];
				}
			}
		}
		else if (inputsChanged)
		{
			// A change of inputs marks exactly which move the server replayed.
			int counted = move;
			int offset = LLG_REPORTS_KEPT;
			for (int later = 0; later < m_aLLGReports.Count(); later += LLG_REPORT_SIZE)
			{
				int candidate = m_aLLGReports[later];
				int earlier = LLG_FindReport(candidate - 1);
				if (earlier >= 0 && vector.DistanceSq(LLG_ReportVector(later + 1), inputs) == 0
					&& vector.DistanceSq(LLG_ReportVector(earlier + 1), inputs) > 0
					&& Math.AbsInt(candidate - counted) < offset)
				{
					offset = Math.AbsInt(candidate - counted);
					move = candidate;
				}
			}
		}
		int chosen = LLG_FindReport(move);
		if (chosen < 0)
		{
			// A newer report shows this move was lost on the way; the server still replayed it.
			if (move >= 0 && move < m_iLLGNewest)
				m_iLLGMove = move;
			return;
		}
		vector origin = LLG_ReportVector(chosen + 4);
		if (vector.Distance(pose[3], origin) > LLG_FOLLOW_METRES)
			return;
		m_iLLGMove = move;
		m_fLLGHeardAt = GetWorld().GetWorldTime();
		vector basis[3];
		float rotation[4];
		for (int part = 0; part < 4; part++)
			rotation[part] = m_aLLGReports[chosen + 7 + part];
		Math3D.QuatToMatrix(rotation, basis);
		for (int row = 0; row < 3; row++)
			pose[row] = basis[row];
		pose[3] = origin;
		SetWorldTransform(pose);
		Update();
		physics.SetVelocity(LLG_ReportVector(chosen + 11));
		physics.SetAngularVelocity(LLG_ReportVector(chosen + 14));
		physics.SetActive(ActiveState.ACTIVE);
	}

	protected int LLG_FindReport(int move)
	{
		for (int start = 0; start < m_aLLGReports.Count(); start += LLG_REPORT_SIZE)
		{
			if (m_aLLGReports[start] == move)
				return start;
		}
		return -1;
	}

	protected vector LLG_ReportVector(int start)
	{
		return Vector(m_aLLGReports[start], m_aLLGReports[start + 1], m_aLLGReports[start + 2]);
	}
}
