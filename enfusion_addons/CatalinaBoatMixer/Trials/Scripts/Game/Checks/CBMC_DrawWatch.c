//! Watches how the engine draws a body against the ship it rides. Between physics steps the engine
//! draws every moving body at its last step pose moved along the velocity it has right after the
//! step, so a body and the ship stay together on screen only while both have their true velocities
//! then. Once a frame the watch reads where the body's centre of mass is drawn in the ship's drawn
//! frame and where it is in the ship's frame from both physics poses of the last step. The drawing
//! error, drawn place less physics place, changes from frame to frame only by the body's motion on
//! the deck over the part of a step the engine draws back, while the body is drawn with the ship; a
//! body drawn off the ship jumps by up to a step of the ship's travel. Error changes of more than
//! RMS_METRES a frame on average, or MAX_METRES in any one frame, are a visible jerk. The body's own
//! motion on the deck, slides and stutters of the physics included, is not judged.
class CBMC_DrawWatch
{
	static const float RMS_METRES = 0.001;
	static const float MAX_METRES = 0.003;
	//! A body drawn off the ship shows between steps, so frames must outnumber physics steps at
	//! least this many times over for the watch to see it. A jeep drawn a step off the ship still
	//! read 6 mm rms and 40 mm at most a frame at one frame a step.
	static const float MIN_FRAMES_PER_STEP = 1.25;

	protected bool m_bHasLast;
	protected vector m_vLastDrawn;
	protected vector m_vLastStep;
	protected float m_fLastTime;
	protected int m_iFrames;
	protected float m_fSeconds;
	protected float m_fStepSeconds;
	//! Frame-to-frame changes of the drawing error, judged.
	protected float m_fErrorSquares;
	protected float m_fErrorMax;
	//! Frame-to-frame drawn motion and physics motion against the ship, reported.
	protected float m_fDrawnSquares;
	protected float m_fDrawnMax;
	protected float m_fStepSquares;

	//------------------------------------------------------------------------------------------------
	//! Starts a new window.
	void Reset()
	{
		m_bHasLast = false;
		m_iFrames = 0;
		m_fSeconds = 0;
		m_fErrorSquares = 0;
		m_fErrorMax = 0;
		m_fDrawnSquares = 0;
		m_fDrawnMax = 0;
		m_fStepSquares = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Reads the frame just drawn: call once a frame before the frame's physics, from a check's Update.
	void Sample(IEntity ship, IEntity body)
	{
		Physics shipPhysics = ship.GetPhysics();
		Physics bodyPhysics = body.GetPhysics();
		if (!shipPhysics || !bodyPhysics)
		{
			m_bHasLast = false;
			return;
		}

		BaseWorld world = ship.GetWorld();
		float now = world.GetWorldTime() / 1000;
		m_fStepSeconds = world.GetPhysicsTimeSlice();
		vector drawn = DrawnLocal(ship, body);
		vector step = StepLocal(shipPhysics, bodyPhysics);
		if (m_bHasLast && now > m_fLastTime)
		{
			m_iFrames++;
			m_fSeconds += now - m_fLastTime;
			float error = vector.Distance(drawn - step, m_vLastDrawn - m_vLastStep);
			m_fErrorSquares += error * error;
			m_fErrorMax = Math.Max(m_fErrorMax, error);
			float drawnMove = vector.Distance(drawn, m_vLastDrawn);
			m_fDrawnSquares += drawnMove * drawnMove;
			m_fDrawnMax = Math.Max(m_fDrawnMax, drawnMove);
			float stepMove = vector.Distance(step, m_vLastStep);
			m_fStepSquares += stepMove * stepMove;
		}

		m_bHasLast = true;
		m_vLastDrawn = drawn;
		m_vLastStep = step;
		m_fLastTime = now;
	}

	//------------------------------------------------------------------------------------------------
	//! The body's drawn centre of mass in the ship's drawn model frame.
	static vector DrawnLocal(IEntity ship, IEntity body)
	{
		return ship.CoordToLocal(body.CoordToParent(body.GetPhysics().GetCenterOfMass()));
	}

	//------------------------------------------------------------------------------------------------
	//! The body's centre of mass in the ship's model frame from both physics poses of the last step,
	//! which are centred on the centres of mass.
	protected static vector StepLocal(Physics ship, Physics body)
	{
		vector shipTransform[4];
		vector bodyTransform[4];
		ship.GetDirectWorldTransform(shipTransform);
		body.GetDirectWorldTransform(bodyTransform);
		vector offset = bodyTransform[3] - shipTransform[3];
		return Vector(vector.Dot(offset, shipTransform[0]), vector.Dot(offset, shipTransform[1]), vector.Dot(offset, shipTransform[2])) + ship.GetCenterOfMass();
	}

	//------------------------------------------------------------------------------------------------
	vector GetDrawnLocal()
	{
		return m_vLastDrawn;
	}

	//------------------------------------------------------------------------------------------------
	float GetFramesPerStep()
	{
		if (m_fSeconds <= 0 || m_fStepSeconds <= 0)
			return 0;

		return m_iFrames * m_fStepSeconds / m_fSeconds;
	}

	//------------------------------------------------------------------------------------------------
	protected float Rms(float squares)
	{
		if (m_iFrames == 0)
			return 0;

		return Math.Sqrt(squares / m_iFrames);
	}

	//------------------------------------------------------------------------------------------------
	//! Whether the window's frames outnumbered the steps enough to see a jerk, and the body was drawn
	//! with the ship.
	bool IsSmooth()
	{
		return m_iFrames > 0 && GetFramesPerStep() >= MIN_FRAMES_PER_STEP && Rms(m_fErrorSquares) <= RMS_METRES && m_fErrorMax <= MAX_METRES;
	}

	//------------------------------------------------------------------------------------------------
	//! The window: the judged frame-to-frame change of the drawing error, and for comparison the drawn
	//! motion against the ship and the body's own motion on the deck between consecutive frames.
	string Describe()
	{
		string measured = " measured=1";
		if (m_iFrames == 0 || GetFramesPerStep() < MIN_FRAMES_PER_STEP)
			measured = " measured=0 reason=too_few_frames_per_step";

		string text = measured + string.Format(" drawn_frames=%1 frames_per_step=%2 error_rms_mm=%3 error_max_mm=%4 limits_mm=%5/%6", m_iFrames, GetFramesPerStep().ToString(-1, 2), (Rms(m_fErrorSquares) * 1000).ToString(-1, 2), (m_fErrorMax * 1000).ToString(-1, 2), RMS_METRES * 1000, MAX_METRES * 1000);
		return text + string.Format(" drawn_rms_mm=%1 drawn_max_mm=%2 step_rms_mm=%3", (Rms(m_fDrawnSquares) * 1000).ToString(-1, 2), (m_fDrawnMax * 1000).ToString(-1, 2), (Rms(m_fStepSquares) * 1000).ToString(-1, 2));
	}
}

//! Judge rendered motion over consecutive frames independently of the playback target and clock.
class CBMC_DeckVehicleWatch
{
	static const float FRAME_JUMP_METRES = 0.01;
	static const float SPEEDOMETER_JUMP = 1;
	static const float SPEED_JUMP_KMH = 1;
	Vehicle Body;
	ref array<vector> Last = {};
	ref array<vector> Before = {};
	float LastAt;
	float BeforeAt;
	int Frames;
	float MostJump;
	float JumpAt;
	SignalsManagerComponent Signals;
	int Speedometer = -1;
	float SpeedLast;
	float SpeedBefore;
	float SpeedLow;
	float SpeedHigh;
	float MostSpeedJump;
	float SpeedJumpAt;
	int VelocityFrames;
	float MostVelocityJump;
	float VelocityJumpAt;
	int NativeFrames;
	float MostNativeVelocityStep;
	float NativeStepAt;
	string NativeStepStage;
	protected vector m_vNativeAcceleration;
	protected vector m_vNativeLastAcceleration;
	protected float m_fNativeStepSeconds;
	protected float m_fNativeStepError;
	protected vector m_vVelocityBefore, m_vVelocityLast;
	protected float m_fVelocityBeforeAt = -1;
	protected float m_fVelocityLastAt = -1;
	protected int m_iVelocityStep = -1;
	protected vector m_vVelocityJumpBefore, m_vVelocityJumpAfter, m_vVelocityError;
	protected float m_fVelocityJumpStep;
	protected bool m_bVelocityJumpOwned;

	//! Read the native solver before presentation can overwrite the physical body.
	void MeasureNativeStep(float t, float timeSlice, string stage)
	{
		if (!Body || timeSlice <= 0)
			return;
		RplComponent replication = RplComponent.Cast(Body.FindComponent(RplComponent));
		if (Replication.IsClient() && replication && !replication.IsOwner())
			return;
		VehicleBaseSimulation simulation = VehicleBaseSimulation.Cast(Body.FindComponent(VehicleBaseSimulation));
		if (!simulation)
			return;
		vector acceleration = simulation.GetAcceleration();
		float step = acceleration.Length() * timeSlice * 3.6;
		float error = vector.Distance(acceleration, m_vNativeLastAcceleration) * timeSlice * 3.6;
		m_vNativeLastAcceleration = acceleration;
		NativeFrames++;
		// Like the body-velocity check, allow steady acceleration and require a discontinuity.
		if (NativeFrames < 2 || error <= SPEED_JUMP_KMH || step <= MostNativeVelocityStep)
			return;
		MostNativeVelocityStep = step;
		NativeStepAt = t;
		NativeStepStage = stage;
		m_vNativeAcceleration = acceleration;
		m_fNativeStepSeconds = timeSlice;
		m_fNativeStepError = error;
	}

	//! World velocity after restoring the solver's temporary deck subtraction, independent of gauges.
	void MeasureVelocity(IEntity ship, float t)
	{
		RplComponent replication = RplComponent.Cast(Body.FindComponent(RplComponent));
		// An unowned client proxy is not simulating; its native velocity can legitimately be zero.
		if (Replication.IsClient() && replication && !replication.IsOwner())
		{
			m_fVelocityBeforeAt = -1;
			m_fVelocityLastAt = -1;
			return;
		}
		Physics physics = Body.GetPhysics();
		if (!physics || t <= m_fVelocityLastAt)
			return;
		vector velocity = physics.GetVelocity();
		CBM_FlightDeckComponent deck = CBM_FlightDeckComponent.Cast(ship.FindComponent(CBM_FlightDeckComponent));
		if (deck)
			velocity += deck.GetAppliedShift(Body);
		World world = ship.GetWorld();
		FuelConsumptionSystem timing = FuelConsumptionSystem.Cast(world.FindSystem(FuelConsumptionSystem));
		if (timing)
		{
			int physicsStep = timing.CBM_PhysicsStep();
			// A rendered frame without a physics step is not a new acceleration sample.
			// Still measure changed velocity here: native reconciliation can run between steps.
			if (physicsStep == m_iVelocityStep && velocity == m_vVelocityLast)
				return;
			m_iVelocityStep = physicsStep;
		}
		if (m_fVelocityBeforeAt >= 0)
		{
			float step = t - m_fVelocityLastAt;
			float scale = step / (m_fVelocityLastAt - m_fVelocityBeforeAt);
			vector error = (velocity - m_vVelocityLast - (m_vVelocityLast - m_vVelocityBefore) * scale) * 3.6;
			float change = vector.Distance(velocity, m_vVelocityLast) * 3.6;
			VelocityFrames++;
			// A changed acceleration alone is not a speed jump; the velocity must actually step.
			if (error.Length() > SPEED_JUMP_KMH && change > MostVelocityJump)
			{
				MostVelocityJump = change;
				VelocityJumpAt = t;
				m_vVelocityJumpBefore = m_vVelocityLast;
				m_vVelocityJumpAfter = velocity;
				m_vVelocityError = error;
				m_fVelocityJumpStep = step;
				m_bVelocityJumpOwned = !replication || replication.IsOwner();
			}
		}
		m_vVelocityBefore = m_vVelocityLast;
		m_fVelocityBeforeAt = m_fVelocityLastAt;
		m_vVelocityLast = velocity;
		m_fVelocityLastAt = t;
	}

	bool VelocityPassed()
	{
		return VelocityFrames > 0 && NativeFrames > 0 && MostVelocityJump < SPEED_JUMP_KMH && MostNativeVelocityStep < SPEED_JUMP_KMH;
	}

	string VelocityDetails()
	{
		float horizontal = Math.Sqrt(m_vVelocityError[0] * m_vVelocityError[0] + m_vVelocityError[2] * m_vVelocityError[2]);
		return string.Format("frames=%1 most_jump_kmh=%2 at_t=%3 dt_s=%4 horizontal_error_kmh=%5 vertical_error_kmh=%6 owned=%7 limit_kmh=%8", VelocityFrames, MostVelocityJump.ToString(-1, 3), VelocityJumpAt.ToString(-1, 3), m_fVelocityJumpStep.ToString(-1, 3), horizontal.ToString(-1, 3), Math.AbsFloat(m_vVelocityError[1]).ToString(-1, 3), m_bVelocityJumpOwned, SPEED_JUMP_KMH) + string.Format(" before_mps=%1 after_mps=%2 expected_mps=%3", m_vVelocityJumpBefore, m_vVelocityJumpAfter, m_vVelocityJumpAfter - m_vVelocityError / 3.6) + string.Format(" native_steps=%1 native_step_kmh=%2 native_at_t=%3 native_dt_s=%4 native_acceleration_mps2=%5 native_stage=%6 native_error_kmh=%7", NativeFrames, MostNativeVelocityStep.ToString(-1, 3), NativeStepAt.ToString(-1, 3), m_fNativeStepSeconds.ToString(-1, 4), m_vNativeAcceleration, NativeStepStage, m_fNativeStepError.ToString(-1, 3));
	}

	float Sample(IEntity ship, float t, IEntity body = null)
	{
		if (!body)
			body = Body;
		if (Frames > 0 && t <= LastAt)
			return t;
		vector mins, maxs;
		vector world[4];
		body.GetBounds(mins, maxs);
		body.GetWorldTransform(world);
		array<vector> corners = {};
		for (int corner = 0; corner < 8; corner++)
		{
			vector point = mins;
			for (int axis = 0; axis < 3; axis++)
			{
				if (corner & (1 << axis))
					point[axis] = maxs[axis];
			}
			vector actual = ship.CoordToLocal(point.Multiply4(world));
			corners.Insert(actual);
		}
		if (Before.Count() == corners.Count())
		{
			float scale = (t - LastAt) / Math.Max(LastAt - BeforeAt, 0.001);
			foreach (int index, vector place : corners)
			{
				float jump = vector.Distance(place, Last[index] + (Last[index] - Before[index]) * scale);
				if (jump > MostJump)
				{
					MostJump = jump;
					JumpAt = t;
				}
			}
		}
		Before = Last;
		Last = corners;
		if (Speedometer >= 0)
			MeasureSpeed(Signals.GetSignalValue(Speedometer), t);
		Advance(t);
		return t;
	}

	//! Drops the two frames behind the trend, so frames left out since are not read as motion.
	void Restart()
	{
		Before = {};
		Last = {};
	}

	void MeasureSpeed(float reading, float t)
	{
		if (Frames == 0)
		{
			SpeedLow = reading;
			SpeedHigh = reading;
		}
		SpeedLow = Math.Min(SpeedLow, reading);
		SpeedHigh = Math.Max(SpeedHigh, reading);
		if (Frames > 1)
		{
			float scale = (t - LastAt) / Math.Max(LastAt - BeforeAt, 0.001);
			float jump = Math.AbsFloat(reading - SpeedLast - (SpeedLast - SpeedBefore) * scale);
			if (jump > MostSpeedJump)
			{
				MostSpeedJump = jump;
				SpeedJumpAt = t;
			}
		}
		SpeedBefore = SpeedLast;
		SpeedLast = reading;
	}

	void Advance(float t)
	{
		BeforeAt = LastAt;
		LastAt = t;
		Frames++;
	}
}
