// Visual ball fixture for the shared gravity and shove formulas.
class RV_WallLiftBallClass : GenericEntityClass {}

class RV_WallLiftBall : GenericEntity
{
	RV_StraightWallLiftExperimentComponent Experiment;
	ref Shape Visual;
	float RestY;
	float Radius = 0.5;
	float PeakHeight;
	int Index;
	bool PassedWall;
	bool Landed;
	int FieldBand;
	float Acceleration;
	vector LiftDirection;
	bool Pushed;
	float FlightTime;
	float PredictedFlightTime;
	float LaunchSpeed;
	float LandingGap;
	float ImpactHeight;

	void RV_WallLiftBall(IEntitySource src, IEntity parent)
	{
		SetFlags(EntityFlags.ACTIVE | EntityFlags.TRACEABLE);
		SetEventMask(EntityEvent.SIMULATE | EntityEvent.CONTACT);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (Experiment) Experiment.SimulateBall(this, timeSlice);
	}
	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (Experiment) Experiment.OnBallContact(this, other);
	}
}

[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Ball experiment with the dynamic gravity field, continuous outward force and an optional single angled shove.")]
class RV_StraightWallLiftExperimentComponentClass : RV_StraightWallExperimentComponentClass {}

class RV_StraightWallLiftExperimentComponent : RV_StraightWallExperimentComponent
{
	protected ref RV_WallGravity m_BallModel;
	protected float m_fFieldHeight;
	[Attribute("1", UIWidgets.CheckBox, "Repeat the authored movement with fresh balls after every ball lands.", category: "Experiment")]
	protected bool m_bRepeat;
	[Attribute("0", UIWidgets.CheckBox, "Apply one impulse at wall contact. Disable to observe the continuous gravity and outward forces alone.", category: "Experiment")]
	protected bool m_bPushEnabled;
	[Attribute("10", UIWidgets.EditBox, "Ball fixture: maximum predicted flight time in seconds. Uses the shared closing-speed rebound and calculated angle. Production trials use the zone's Push Max Flight Seconds.", category: "Experiment")]
	protected float m_fPushMaxFlightSeconds;
	override protected bool UsesProductionContact() { return false; }

	protected ref array<RV_WallLiftBall> m_Balls = {};
	protected float m_fGravity;
	protected bool m_bReported;
	protected string m_sLastLanding;

	override protected void BeginCycle()
	{
		ClearBalls();
		m_fFieldHeight = m_FieldSettings.m_fLiftHeight;
		vector gravity = PhysicsWorld.GetGravity(GetOwner());
		m_fGravity = -gravity[1];
		if (m_fGravity <= 0) { Reject("test requires downward world gravity"); return; }
		m_BallModel = new RV_WallGravity();
		m_BallModel.StartDistance = m_fGravityStartDistance;
		m_BallModel.LiftoffDistance = m_fLiftoffDistance;
		m_BallModel.TargetClearance = m_fFieldHeight;
		m_BallModel.Gravity = m_fGravity;
		m_BallModel.ApproachGravityScale = m_FieldSettings.m_fApproachGravityScale;
		m_BallModel.EntryFadeDistance = m_FieldSettings.m_fGravityEntryFadeDistance;
		m_BallModel.MaxDriftAcceleration = m_FieldSettings.m_fDriftAcceleration;
		m_fClock = 0;
		m_fLastReport = 0;
		m_fWallSpeed = 0;
		m_bReported = false;
		m_bSettled = false;
		m_sLastLanding = "";
		m_fFocusOffset = -30;
		m_bResetting = false;
		m_iCycle++;
		m_Provider.SetRuntimeAvailable(true);
		// Leave travel after the last row so the wall does not stop mid-flight.
		array<float> fractions = {0.25, 0.4, 0.55, 0.7};
		array<float> masses = {1, 100, 10000};
		array<int> colours = {0xFFFFCC33, 0xFF33CCFF, 0xFFFF66BB};
		vector tangent = Vector(m_Inward[2], 0, -m_Inward[0]);
		foreach (int row, float fraction : fractions)
		{
			foreach (int lane, float mass : masses)
			{
				EntitySpawnParams spawn = new EntitySpawnParams();
				spawn.TransformMode = ETransformMode.WORLD;
				Math3D.MatrixIdentity4(spawn.Transform);
				vector position = m_InitialWallCentre + m_Inward * (fraction * m_Schedule.m_fLength + 0.5) + tangent * ((row - 1.5) * 20 + (lane - 1) * 4);
				position[1] = 12;
				spawn.Transform[3] = position;
				RV_WallLiftBall ball = RV_WallLiftBall.Cast(GetGame().SpawnEntity(RV_WallLiftBall, GetOwner().GetWorld(), spawn));
				if (!ball) { Reject("ball spawn failed"); return; }
				m_Balls.Insert(ball);
				PhysicsGeom sphere = PhysicsGeom.CreateSphere(ball.Radius);
				PhysicsGeomDef geometry[1];
				geometry[0] = new PhysicsGeomDef("LiftBall", sphere, TEST_MATERIAL, EPhysicsLayerDefs.Dynamic);
				Math3D.MatrixIdentity4(geometry[0].Frame);
				Physics physics = Physics.CreateDynamicEx(ball, vector.Zero, mass, geometry);
				if (!physics) { sphere.Destroy(); Reject("ball physics failed"); return; }
				physics.EnableGravity(true);
				physics.SetDamping(0, 0);
				physics.EnableCCD(0.2, 0.45);
				physics.SetActive(ActiveState.ACTIVE);
				ball.SetFlags(EntityFlags.UPDATE_LINK);
				ball.Update();
				ball.Index = m_Balls.Count() - 1;
				ball.Experiment = this;
				ball.Visual = Shape.CreateSphere(colours[lane], ShapeFlags.VISIBLE, vector.Zero, ball.Radius);
			}
		}
		m_bReady = true;
		PrintFormat("RV_LIFT event=start cycle=%1 width=%2 start=%3 liftoff=%4 height=%5 gravity=%6", m_iCycle, m_fWidth, m_fGravityStartDistance, m_fLiftoffDistance, m_fFieldHeight, m_fGravity);
		GetGame().GetCallqueue().CallLater(TriggerWall, 3000, false);
	}

	override protected void TriggerWall()
	{
		// Record each ball's actual settled height; no assumed platform elevation.
		foreach (RV_WallLiftBall ball : m_Balls)
		{
			vector pose[4];
			ball.GetPhysics().GetDirectWorldTransform(pose);
			ball.RestY = pose[3][1];
			ball.GetPhysics().SetVelocity(vector.Zero);
			ball.GetPhysics().SetAngularVelocity(vector.Zero);
			// Park the settled fixture until the field actually reaches it.
			// Waking every distant, undamped sphere defeats native resting sleep.
			ball.GetPhysics().SetActive(ActiveState.INACTIVE);
			PrintFormat("RV_LIFT event=settled cycle=%1 ball=%2 position=%3 velocity=%4", m_iCycle, ball.Index, pose[3], ball.GetPhysics().GetVelocity());
		}
		m_bSettled = true;
		if (!m_Motion.TriggerStraightWallMovement()) Reject("motion trigger failed");
	}

	protected int FieldBand(float gap)
	{
		if (gap >= m_fGravityStartDistance) return 0;
		if (gap >= m_fLiftoffDistance) return 1;
		return 2;
	}

	void SimulateBall(RV_WallLiftBall ball, float dt)
	{
		if (!m_bReady || m_bResetting || !m_bSettled || dt <= 0) return;
		Physics physics = ball.GetPhysics();
		vector pose[4];
		physics.GetDirectWorldTransform(pose);
		float gap = vector.Dot(pose[3] - m_WallCentre, m_Inward) - ball.Radius;
		float height = pose[3][1] - ball.RestY;
		vector velocity = physics.GetVelocity();
		ball.PeakHeight = Math.Max(ball.PeakHeight, height);
		if (ball.Pushed && !ball.Landed) ball.FlightTime += dt;
		int band = FieldBand(gap);
		if (band != ball.FieldBand)
		{
			if (ball.FieldBand == 0 && band != 0)
				ball.LiftDirection = RV_WallLift.RandomizeDirection(vector.Up);
			PrintFormat("RV_LIFT event=crossing cycle=%1 ball=%2 from=%3 to=%4 gap=%5 height=%6 vertical=%7 acceleration=%8", m_iCycle, ball.Index, ball.FieldBand, band, gap, height, velocity[1], ball.Acceleration);
			ball.FieldBand = band;
		}
		if (gap < 0 && !ball.PassedWall)
		{
			ball.PassedWall = true;
			PrintFormat("RV_LIFT event=wall_pass cycle=%1 ball=%2 height=%3 vertical=%4 normal=%5 acceleration=%6", m_iCycle, ball.Index, height, velocity[1], vector.Dot(velocity, m_Inward), ball.Acceleration);
			if (m_bPushEnabled) PushBall(ball, gap, height, velocity);
			velocity = physics.GetVelocity();
		}
		// A leading-edge overlap still intersects the field. Only a sphere fully
		// behind the plane leaves it; contact must not switch on ordinary gravity.
		if (band == 0 || gap + 2 * ball.Radius < 0) { ball.Acceleration = -m_fGravity; return; }
		vector bottom = pose[3] - vector.Up * ball.Radius;
		float clearance;
		if (gap < m_fLiftoffDistance) clearance = bottom[1] - RV_WallLift.SurfaceHeight(ball, bottom);
		float closingSpeed = m_Motion.GetStraightWallSpeed() - vector.Dot(velocity, m_Inward);
		ball.Acceleration = m_BallModel.Acceleration(gap, clearance, velocity[1], closingSpeed, ball.Acceleration, dt);
		float correction = m_fGravity + ball.Acceleration;
		physics.SetActive(ActiveState.ACTIVE);
		vector acceleration = vector.Up * correction + m_Inward * m_BallModel.DriftAcceleration(gap);
		if (ball.Acceleration > 0)
			acceleration += (ball.LiftDirection - vector.Up) * ball.Acceleration;
		physics.ApplyImpulse(acceleration * (physics.GetMass() * dt));
	}

	protected void PushBall(RV_WallLiftBall ball, float gap, float height, vector velocity)
	{
		float wallSpeed = m_Motion.GetStraightWallSpeed();
		float target = (m_fLiftoffDistance + m_fGravityStartDistance) * 0.5;
		float normalSpeed = vector.Dot(velocity, m_Inward);
		float launchSpeed, verticalSpeed, flightTime;
		float closingSpeed = RV_WallGravity.ClosingSpeed(wallSpeed, velocity, m_Inward);
		vector pose[4];
		ball.GetPhysics().GetDirectWorldTransform(pose);
		vector bottom = pose[3] - vector.Up * ball.Radius;
		float clearance = bottom[1] - RV_WallLift.SurfaceHeight(ball, bottom);
		if (!RV_WallShove.Calculate(m_BallModel, gap, clearance, wallSpeed,
			closingSpeed, m_fPushMaxFlightSeconds, launchSpeed, verticalSpeed, flightTime))
		{
			m_sLastLanding = "Push inputs have no return estimate";
			PrintFormat("RV_PUSH event=no_solution cycle=%1 ball=%2 target=%3 height=%4 vertical=%5", m_iCycle, ball.Index, target, height, velocity[1]);
			return;
		}
		Physics physics = ball.GetPhysics();
		float deltaSpeed = launchSpeed - normalSpeed;
		float deltaVertical = verticalSpeed - velocity[1];
		vector delta = RV_WallShove.RandomizeDirection(m_Inward * deltaSpeed + vector.Up * deltaVertical,
			m_FieldSettings.m_fShoveHorizontalRandomness, m_FieldSettings.m_fShoveVerticalRandomness);
		physics.ApplyImpulse(delta * physics.GetMass());
		ball.LiftDirection = RV_WallLift.RandomizeDirection(vector.Up);
		ball.Pushed = true;
		ball.LaunchSpeed = vector.Dot(physics.GetVelocity(), m_Inward);
		ball.PredictedFlightTime = flightTime;
		ball.ImpactHeight = height;
		PrintFormat("RV_PUSH event=launch cycle=%1 ball=%2 speed=%3 relativeSpeed=%4 target=%5 predictedFlight=%6 horizontalImpulse=%7 angle=%8 velocity=%9", m_iCycle, ball.Index, ball.LaunchSpeed, ball.LaunchSpeed - wallSpeed, target, flightTime, physics.GetMass() * deltaSpeed, Math.Atan2(deltaVertical, deltaSpeed) * Math.RAD2DEG, physics.GetVelocity());
		PrintFormat("RV_PUSH event=contact_field cycle=%1 ball=%2 gap=%3 acceleration=%4 timeCapped=%5", m_iCycle, ball.Index, gap, ball.Acceleration, flightTime >= m_fPushMaxFlightSeconds);
	}

	void OnBallContact(RV_WallLiftBall ball, IEntity other)
	{
		if (!m_bReady || !ball.PassedWall || ball.Landed || other != m_Runway) return;
		ball.Landed = true;
		m_sLastLanding = string.Format("Last ball: peak %1 m", Math.Round(ball.PeakHeight * 100) / 100);
		PrintFormat("RV_LIFT event=landing cycle=%1 ball=%2 peak=%3", m_iCycle, ball.Index, ball.PeakHeight);
		if (ball.Pushed)
		{
			vector pose[4];
			ball.GetPhysics().GetDirectWorldTransform(pose);
			ball.LandingGap = vector.Dot(pose[3] - m_WallCentre, m_Inward) - ball.Radius;
			m_sLastLanding = string.Format("Last flight: %1 s | landing %2 m from wall | launch %3 m/s", Math.Round(ball.FlightTime * 100) / 100, Math.Round(ball.LandingGap * 100) / 100, Math.Round(ball.LaunchSpeed * 100) / 100);
			PrintFormat("RV_PUSH event=landing cycle=%1 ball=%2 flight=%3 predictedFlight=%4 gap=%5 speed=%6 extraRise=%7", m_iCycle, ball.Index, ball.FlightTime, ball.PredictedFlightTime, ball.LandingGap, ball.LaunchSpeed, ball.PeakHeight - ball.ImpactHeight);
		}
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!UpdateWallFrame(timeSlice)) return;
		float travel = m_Motion.GetStraightWallTravelDistance();
		int landed;
		bool focusFound;
		RV_WallLiftBall focused;
		foreach (RV_WallLiftBall ball : m_Balls)
		{
			vector pose[4];
			ball.GetPhysics().GetDirectWorldTransform(pose);
			ball.Visual.SetMatrix(pose);
			if (ball.Landed) landed++;
			else if (m_bSettled && vector.Dot(pose[3] - m_WallCentre, m_Inward) - ball.Radius <= m_fGravityStartDistance)
				ball.GetPhysics().SetActive(ActiveState.ACTIVE);
			if (!ball.Landed && !focusFound)
			{
				int row = ball.Index / 3;
				m_fFocusOffset = Math.Lerp(m_fFocusOffset, (row - 1.5) * 20, Math.Min(1, timeSlice * 2));
				focusFound = true;
				focused = ball;
			}
		}
		m_Markers.Clear();
		DrawMarker(0, 0xFFFF4444, 4);
		DrawMarker(m_fLiftoffDistance, 0xFFFFFF33, 0);
		DrawMarker(m_fGravityStartDistance, 0xFF33CCFF, 0);
		DrawMarker(m_fWidth, 0xFF44FF66, 0);
		vector tangent = Vector(m_Inward[2], 0, -m_Inward[0]);
		m_Camera.Focus = m_WallCentre + tangent * m_fFocusOffset + m_Inward * (m_fWidth * 0.65) + vector.Up * 1.5;
		string observation = "Waiting for outer-field entry";
		if (focused)
		{
			vector focusBody[4];
			focused.GetPhysics().GetDirectWorldTransform(focusBody);
			float focusGap = vector.Dot(focusBody[3] - m_WallCentre, m_Inward) - focused.Radius;
			float acceleration = -m_fGravity;
			if (focusGap + 2 * focused.Radius >= 0) acceleration = focused.Acceleration;
			float closingSpeed = m_fWallSpeed - vector.Dot(focused.GetPhysics().GetVelocity(), m_Inward);
			observation = string.Format("Closing speed %1 m/s | vertical acceleration %2 m/s2 (up +)", Math.Round(closingSpeed * 100) / 100, Math.Round(acceleration * 100) / 100);
			vector midpoint = (focusBody[3] + m_Camera.Focus) * 0.5;
			m_Camera.Focus = midpoint;
			m_Camera.ViewScale = Math.Max(1, vector.Distance(focusBody[3], m_WallCentre + tangent * m_fFocusOffset) / 30);
		}
		else m_Camera.ViewScale = 1;
		string mode = "Gravity only";
		if (m_bPushEnabled)
		{
			mode = string.Format("One calculated shove | flight cap %1 s | target %2 m", m_fPushMaxFlightSeconds, (m_fLiftoffDistance + m_fGravityStartDistance) * 0.5);
			if (focused && focused.Pushed)
				observation = string.Format("Launch %1 m/s | flight %2 s | predicted %3 s", Math.Round(focused.LaunchSpeed * 100) / 100, Math.Round(focused.FlightTime * 100) / 100, Math.Round(focused.PredictedFlightTime * 100) / 100);
		}
		m_Label.SetText(string.Format("%1 | cycle %2 | wall %3 m/s | landed %4 / %5\nRed: wall | yellow: dynamic lift at %6 m | blue: entry at %7 m\nYellow 1 kg, blue 100 kg, pink 10,000 kg | physics-driven gravity\n%8\n%9", mode, m_iCycle, Math.Round(m_fWallSpeed * 100) / 100, landed, m_Balls.Count(), m_fLiftoffDistance, m_fGravityStartDistance, observation, m_sLastLanding));
		if (m_fClock - m_fLastReport >= 5)
		{
			m_fLastReport = m_fClock;
			PrintFormat("RV_LIFT event=sample cycle=%1 time=%2 travel=%3 wallSpeed=%4 landed=%5", m_iCycle, m_fClock, travel, m_fWallSpeed, landed);
		}
		if (!m_bReported && m_Motion.IsStraightWallTravelComplete() && landed == m_Balls.Count())
		{
			m_bReported = true;
			PrintFormat("RV_LIFT event=complete cycle=%1 landed=%2 total=%3", m_iCycle, landed, m_Balls.Count());
			if (m_bRepeat)
			{
				m_bResetting = true;
				m_Provider.SetRuntimeAvailable(false);
				GetGame().GetCallqueue().CallLater(BeginCycle, 3000, false);
			}
		}
	}

	protected void ClearBalls()
	{
		foreach (RV_WallLiftBall ball : m_Balls)
		{
			if (!ball) continue;
			ball.Experiment = null;
			SCR_EntityHelper.DeleteEntityAndChildren(ball);
		}
		m_Balls.Clear();
	}

	override void OnDelete(IEntity owner)
	{
		ClearBalls();
		super.OnDelete(owner);
	}
}
