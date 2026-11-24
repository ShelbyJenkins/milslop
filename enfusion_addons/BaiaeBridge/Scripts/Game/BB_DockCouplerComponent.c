[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Central +Z hinge pin marker. Connects to the next dock's -Z end using the parent dock's BB_DockJointSolverComponent settings.")]
class BB_DockCouplerComponentClass : ScriptComponentClass {}

//! Server connection state; the replicated parent dock solver drives its physics steps.
class BB_DockCouplerComponent : ScriptComponent
{
	protected float m_fElapsed;
	protected float m_fNextAttempt;
	protected BB_DockJointSolverComponent m_Solver;
	// Retain bodies because the marker may be detached before OnDelete.
	protected IEntity m_SourceDock;
	protected IEntity m_ConnectedDock;
	protected Physics6DOFJoint m_Joint;
	protected Physics6DOFJoint m_TransverseStop;
	protected Physics6DOFJoint m_PitchStop;
	protected bool m_bWarnedParent;
	protected bool m_bWarnedSolver;
	protected bool m_bWarnedFit;
	// A neighbour never joined that was found outside the capture limits stays unjoined.
	protected bool m_bUnjoined;
	protected bool m_bBroken;
	protected bool m_bBreakPending;
	protected bool m_bLoadBreak;
	protected string m_sBreakReason;
	protected int m_iBreakMonitorSteps;
	protected float m_fSeparatedTime;
	protected bool m_bPinUnbreakable;
	// Retained after a break so a reset rejoins the same dock.
	protected IEntity m_LastConnectedDock;
	protected ref array<BB_DockClevisComponent> m_aClevises = {};
	protected ref PM_GuidedPull m_ResetPull;
	protected BB_DockClevisComponent m_ResettingClevis;
	protected ref PM_GuidedPull m_CapturePull;
	protected IEntity m_CaptureSource;
	protected IEntity m_CaptureTarget;
	protected Physics6DOFJoint m_CaptureFilter;

	static BB_DockCouplerComponent FindOnDock(IEntity dock)
	{
		if (!dock)
			return null;
		IEntity child = dock.GetChildren();
		while (child)
		{
			BB_DockCouplerComponent coupler = BB_DockCouplerComponent.Cast(child.FindComponent(BB_DockCouplerComponent));
			if (coupler)
				return coupler;
			child = child.GetSibling();
		}
		return null;
	}

	protected bool HaveBodies(IEntity source, IEntity target)
	{
		return source && !source.IsDeleted() && source.GetPhysics() && target && !target.IsDeleted() && target.GetPhysics();
	}

	// A body only marked deleted keeps its physics; deleting it does not always destroy its joints.
	protected static bool BodiesExist(IEntity source, IEntity target)
	{
		return source && source.GetPhysics() && target && target.GetPhysics();
	}

	// A neighbour deleted first must release this seam while both docks still exist.
	protected static ref array<BB_DockCouplerComponent> s_aCouplers = {};

	static void ReleaseJointsOn(IEntity dock)
	{
		foreach (BB_DockCouplerComponent coupler : s_aCouplers)
		{
			if (!coupler || (coupler.m_ConnectedDock != dock && coupler.m_CaptureTarget != dock))
				continue;
			coupler.EndCapture();
			if (coupler.m_Joint && BodiesExist(coupler.m_SourceDock, coupler.m_ConnectedDock))
				coupler.DestroyJoints();
		}
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
		s_aCouplers.Insert(this);
	}

	override void EOnInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode() && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.FRAME);
	}

	// Direct physics transforms are COM-centred; child world transforms can lag one frame.
	protected void ModelTransform(Physics physics, out vector model[4])
	{
		physics.GetDirectWorldTransform(model);
		vector center = physics.GetCenterOfMass();
		model[3] = model[3] - model[0] * center[0] - model[1] * center[1] - model[2] * center[2];
	}

	// The marker has no body and receives FRAME; its parent handles SIMULATE.
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_aClevises.IsEmpty() && (!m_LastConnectedDock || m_LastConnectedDock.IsDeleted()))
			ReleaseClevises();
		if (timeSlice <= 0 || m_bBroken || m_bUnjoined)
			return;
		if (m_Joint)
		{
			if (HaveBodies(m_SourceDock, m_ConnectedDock))
				return;
			// A body is gone; its joint handles may dangle, so drop them unread.
			m_Joint = null;
			m_TransverseStop = null;
			m_PitchStop = null;
			m_SourceDock = null;
			m_ConnectedDock = null;
		}
		m_fElapsed += timeSlice;
		if (m_fElapsed < m_fNextAttempt)
			return;
		m_fNextAttempt = m_fElapsed + 1;

		IEntity source = owner.GetParent();
		Physics sourcePhysics;
		if (source)
			sourcePhysics = source.GetPhysics();
		if (!sourcePhysics || !sourcePhysics.IsDynamic())
		{
			if (!m_bWarnedParent)
				Print("BB_DockCouplerComponent: central pin marker needs a dynamic dock parent", LogLevel.WARNING);
			m_bWarnedParent = true;
			return;
		}
		m_Solver = BB_DockJointSolverComponent.Cast(source.FindComponent(BB_DockJointSolverComponent));
		if (!m_Solver)
		{
			if (!m_bWarnedSolver)
				Print("BB_DockCouplerComponent: " + source.GetName() + " has no BB_DockJointSolverComponent to supply the hinge settings, so its +Z end is not joined", LogLevel.WARNING);
			m_bWarnedSolver = true;
			return;
		}
		BB_DockConfigurationComponent.Apply(source);
		PM_MooringComponent sourceMooring = PM_MooringComponent.Cast(source.FindComponent(PM_MooringComponent));
		if (sourceMooring)
			sourceMooring.InitializeSettings();
		if (m_fElapsed < m_Solver.GetSettleTime())
		{
			m_fNextAttempt = m_Solver.GetSettleTime();
			return;
		}

		vector sourceModel[4], pinLocal[4], pinWorld[4];
		ModelTransform(sourcePhysics, sourceModel);
		owner.GetLocalTransform(pinLocal);
		Math3D.MatrixMultiply4(sourceModel, pinLocal, pinWorld);
		IEntity target = m_CaptureTarget;
		if (m_ResetPull)
			target = m_LastConnectedDock;
		if (!target || target.IsDeleted())
		{
			// Start inside the seam so the probe also finds overlapping neighbours.
			TraceParam trace = new TraceParam();
			trace.Start = pinWorld[3] - sourceModel[1] * m_Solver.GetProbeDrop() - sourceModel[2] * m_Solver.GetCaptureDistance();
			trace.End = trace.Start + sourceModel[2] * (m_Solver.GetReach() + m_Solver.GetCaptureDistance());
			trace.Flags = TraceFlags.ENTS;
			trace.Exclude = source;
			trace.LayerMask = EPhysicsLayerPresets.Projectile;
			if (owner.GetWorld().TraceMove(trace, FilterDock) >= 1)
				return;
			target = trace.TraceEnt;
		}
		if (!target)
			return;
		PM_MooringComponent targetMooring = PM_MooringComponent.Cast(target.FindComponent(PM_MooringComponent));
		if (targetMooring)
			targetMooring.InitializeSettings();
		Physics targetPhysics = target.GetPhysics();
		if (!targetPhysics || !targetPhysics.IsDynamic())
			return;
		vector targetModel[4], targetLocal[4], targetWorld[4];
		ModelTransform(targetPhysics, targetModel);
		Math3D.MatrixCopy(pinLocal, targetLocal);
		targetLocal[3] = Vector(pinLocal[3][0], pinLocal[3][1], m_Solver.GetTargetEndZ());
		Math3D.MatrixMultiply4(targetModel, targetLocal, targetWorld);
		float fitError = vector.Distance(pinWorld[3], targetWorld[3]);
		float axisDot = Math.Min(vector.Dot(sourceModel[2], targetModel[2]), vector.Dot(sourceModel[1], targetModel[1]));
		bool fits = fitError <= m_Solver.GetConnectionTolerance() && axisDot >= Math.Cos(m_Solver.GetAlignmentTolerance() * Math.DEG2RAD);
		if (!fits || (m_CapturePull && !m_CapturePull.IsRampDone()))
		{
			if (m_CapturePull)
			{
				m_fNextAttempt = m_fElapsed;
				return;
			}
			float angle = Math.Acos(Math.Clamp(axisDot, -1, 1)) * Math.RAD2DEG;
			if (fitError <= m_Solver.GetCaptureDistance() && angle <= m_Solver.GetCaptureAngle())
			{
				StartCapture(source, target, fitError, angle);
				m_fNextAttempt = m_fElapsed;
				return;
			}
			if (!m_bWarnedFit)
				Print(string.Format("BB_DockCouplerComponent: %1 and %2 need aligned pins; error=%3 m and %4 degrees (pulled into place up to %5 m and %6 degrees). Place their centres %7 m apart.", source.GetName(), target.GetName(), fitError, angle, m_Solver.GetCaptureDistance(), m_Solver.GetCaptureAngle(), pinLocal[3][2] - m_Solver.GetTargetEndZ()), LogLevel.WARNING);
			m_bWarnedFit = true;
			// Placed outside the limits, it stays unjoined: no pull as it drifts within them later.
			if (!m_LastConnectedDock && !m_ResetPull)
				m_bUnjoined = true;
			return;
		}

		// Each pin retains its authored local position, rather than a shared captured world point.
		vector sourceDirect[4], targetDirect[4], sourceFrame[4], targetFrame[4];
		sourcePhysics.GetDirectWorldTransform(sourceDirect);
		targetPhysics.GetDirectWorldTransform(targetDirect);
		Math3D.MatrixInvMultiply4(sourceDirect, pinWorld, sourceFrame);
		Math3D.MatrixInvMultiply4(targetDirect, targetWorld, targetFrame);
		if (m_Solver.IsHingeBroken())
		{
			m_bBroken = true;
			return;
		}
		// JOINTBREAK identifies the other body, so only the central pin may be breakable.
		float breakImpulse = m_Solver.HingeBreakImpulse();
		m_bPinUnbreakable = breakImpulse > 0 && IsInUnbreakableTime();
		if (m_bPinUnbreakable)
			breakImpulse = -1;
		m_Joint = PhysicsJoint.Create6DOF(source, target, sourceFrame, targetFrame, m_Solver.DisablesDockCollision(), breakImpulse);
		if (!m_Joint)
		{
			Print("BB_DockCouplerComponent: could not create dock joint", LogLevel.WARNING);
			return;
		}
		m_iBreakMonitorSteps = 0;
		m_fSeparatedTime = 0;
		SetPinLimits(m_Joint);
		vector limits = m_Solver.GetTravelLimitsRadians();
		bool hullPitchStop = m_Solver.HullPitchStopEnabled();
		// Linear lever constraints stay effective at hull inertia where angular rows lose restraint.
		float lever = m_Solver.GetStopLeverLength();
		vector transverseTravel = Vector(-1, lever * Math.Sin(limits[2]), lever * Math.Sin(limits[1]));
		m_TransverseStop = CreateLeverStop(source, target, sourceFrame, targetFrame, Vector(lever, 0, 0), transverseTravel);
		if (!hullPitchStop)
		{
			vector pitchTravel = Vector(-1, lever * Math.Sin(limits[0]), -1);
			m_PitchStop = CreateLeverStop(source, target, sourceFrame, targetFrame, Vector(0, 0, lever), pitchTravel);
		}
		if (!m_TransverseStop || (!hullPitchStop && !m_PitchStop))
		{
			DestroyJoints();
			Print("BB_DockCouplerComponent: could not create native lever stops; connection will retry", LogLevel.WARNING);
			return;
		}
		if (m_CaptureFilter)
			m_CaptureFilter.Destroy();
		m_CaptureFilter = null;
		m_SourceDock = source;
		m_ConnectedDock = target;
		m_LastConnectedDock = target;
		BindClevises(source, target);
		Print(string.Format("BB_DockCouplerComponent: joined %1 to %2 with %3 clevis joints; pinError=%4 m; pitch/yaw/roll=%5 degrees; hullPitchStop=%6 (bottoms %7, tops %8 degrees)", source.GetName(), target.GetName(), m_aClevises.Count(), fitError, limits * Math.RAD2DEG, hullPitchStop, m_Solver.GetBottomPitchLimitRadians() * Math.RAD2DEG, m_Solver.GetTopPitchLimitRadians() * Math.RAD2DEG), LogLevel.NORMAL);
	}

	protected void BindClevises(IEntity source, IEntity target)
	{
		m_aClevises.Clear();
		array<BB_DockClevisHalfComponent> halves = {};
		IEntity child = target.GetChildren();
		while (child)
		{
			BB_DockClevisHalfComponent half = BB_DockClevisHalfComponent.Cast(child.FindComponent(BB_DockClevisHalfComponent));
			if (half)
				halves.Insert(half);
			child = child.GetSibling();
		}

		child = source.GetChildren();
		while (child)
		{
			BB_DockClevisComponent clevis = BB_DockClevisComponent.Cast(child.FindComponent(BB_DockClevisComponent));
			if (clevis)
			{
				// Match authored lane positions; waves and cached world poses must not change pairing.
				float across = child.GetLocalTransformAxis(3)[0];
				BB_DockClevisHalfComponent mate;
				float nearest = 0.5;
				foreach (BB_DockClevisHalfComponent half : halves)
				{
					float offset = Math.AbsFloat(half.GetOwner().GetLocalTransformAxis(3)[0] - across);
					if (offset < nearest)
					{
						nearest = offset;
						mate = half;
					}
				}
				m_aClevises.Insert(clevis);
				clevis.Bind(this, mate);
				if (mate)
					halves.RemoveItem(mate);
			}
			child = child.GetSibling();
		}
	}

	protected void ReleaseClevises()
	{
		if (m_ResetPull)
			EndReset(false);
		foreach (BB_DockClevisComponent clevis : m_aClevises)
		{
			if (clevis)
				clevis.Unbind();
		}
		m_aClevises.Clear();
		m_LastConnectedDock = null;
		m_bBreakPending = false;
		if (m_bBroken)
			Unlatch();
		string dockName;
		if (GetOwner().GetParent())
			dockName = GetOwner().GetParent().GetName();
		Print(string.Format("BB_DockCouplerComponent: %1 lost the dock its hinge joined; its clevis joints are hidden", dockName), LogLevel.NORMAL);
	}

	// Returns metres, or -1 when the retained neighbour is unavailable.
	float GetPinGap(IEntity clevis)
	{
		if (!m_LastConnectedDock || m_LastConnectedDock.IsDeleted() || !FindSolver())
			return -1;

		vector local[4];
		clevis.GetLocalTransform(local);
		vector matePin = m_LastConnectedDock.CoordToParent(Vector(local[3][0], local[3][1], m_Solver.GetTargetEndZ()));
		return vector.Distance(clevis.GetOrigin(), matePin);
	}

	protected BB_DockJointSolverComponent FindSolver()
	{
		if (!m_Solver && GetOwner().GetParent())
			m_Solver = BB_DockJointSolverComponent.Cast(GetOwner().GetParent().FindComponent(BB_DockJointSolverComponent));
		return m_Solver;
	}

	void BreakForClevis(BB_DockClevisComponent clevis)
	{
		if (Replication.IsClient())
			return;
		if (m_ResetPull)
			EndReset(false);
		if (m_bBroken || HasIntactClevis())
			return;

		m_bBroken = true;
		if (m_Joint)
		{
			m_bBreakPending = true;
			m_bLoadBreak = false;
			m_sBreakReason = string.Format("clevis joint at %1 destroyed", clevis.GetOwner().GetLocalTransformAxis(3));
		}
		if (FindSolver())
			m_Solver.MarkHingeBroken();
	}

	protected void Unlatch()
	{
		m_bBroken = false;
		m_bWarnedFit = false;
		m_iBreakMonitorSteps = 0;
		m_fSeparatedTime = 0;
		m_fNextAttempt = m_fElapsed;
		if (FindSolver())
			m_Solver.ClearHingeBroken();
	}

	protected vector PointInFrame(vector frame[4], vector offset)
	{
		return frame[3] + frame[0] * offset[0] + frame[1] * offset[1] + frame[2] * offset[2];
	}

	protected bool HasIntactClevis()
	{
		foreach (BB_DockClevisComponent clevis : m_aClevises)
		{
			if (clevis && clevis.IsBound() && !clevis.IsDestroyed())
				return true;
		}
		return false;
	}

	bool IsJoined()
	{
		return m_Joint && !m_bBroken;
	}

	bool StartReset(BB_DockClevisComponent clevis)
	{
		if (Replication.IsClient() || !m_bBroken || m_bBreakPending || m_Joint || m_ResetPull || !FindSolver())
			return false;

		IEntity source = GetOwner().GetParent();
		IEntity target = m_LastConnectedDock;
		if (!source || source.IsDeleted() || !target || target.IsDeleted())
			return false;

		m_ResetPull = CreateSeatPull(source, target, clevis.GetPullTime());
		m_ResettingClevis = clevis;
		Print(string.Format("BB_DockCouplerComponent: reset pulling %1 back to %2", target.GetName(), source.GetName()), LogLevel.NORMAL);
		return true;
	}

	protected PM_GuidedPull CreateSeatPull(IEntity source, IEntity target, float duration)
	{
		vector pinLocal[4], targetLocal[4];
		GetOwner().GetLocalTransform(pinLocal);
		Math3D.MatrixCopy(pinLocal, targetLocal);
		targetLocal[3] = Vector(pinLocal[3][0], pinLocal[3][1], m_Solver.GetTargetEndZ());
		// Three non-collinear points seat heading, roll and pitch.
		float lever = Math.Max(1, m_Solver.GetPinOffset());
		PM_GuidedPull pull = new PM_GuidedPull(target, source, duration);
		pull.AddPoint(PointInFrame(targetLocal, Vector(-lever, 0, 0)), PointInFrame(pinLocal, Vector(-lever, 0, 0)));
		pull.AddPoint(PointInFrame(targetLocal, Vector(lever, 0, 0)), PointInFrame(pinLocal, Vector(lever, 0, 0)));
		pull.AddPoint(PointInFrame(targetLocal, Vector(0, -lever, 0)), PointInFrame(pinLocal, Vector(0, -lever, 0)));
		return pull;
	}

	protected void StartCapture(IEntity source, IEntity target, float fitError, float angle)
	{
		if (m_Solver.DisablesDockCollision())
		{
			vector identity[4];
			Math3D.MatrixIdentity4(identity);
			m_CaptureFilter = PhysicsJoint.Create6DOF(source, target, identity, identity, true, -1);
			if (m_CaptureFilter)
			{
				// Lower > upper frees every axis; this joint only filters hull collision.
				m_CaptureFilter.SetLinearLimits("1 1 1", "-1 -1 -1");
				m_CaptureFilter.SetAngularLimits("1 1 1", "-1 -1 -1");
			}
		}
		m_CapturePull = CreateSeatPull(source, target, m_Solver.GetCaptureTime());
		m_CaptureSource = source;
		m_CaptureTarget = target;
		Print(string.Format("BB_DockCouplerComponent: pulling %1 into place on %2; its pin was %3 m and %4 degrees off", target.GetName(), source.GetName(), fitError, angle), LogLevel.WARNING);
	}

	static const float CAPTURE_RETRY_SECONDS = 30;

	void StepCapture(float timeSlice)
	{
		if (!m_CapturePull)
			return;
		if (m_bBroken)
		{
			EndCapture();
			return;
		}

		float gap = m_CapturePull.Step(timeSlice);
		if (m_Joint)
		{
			if (m_iBreakMonitorSteps >= 2 || m_Solver.HingeBreakImpulse() < 0)
				EndCapture();
			return;
		}

		if (gap < 0 || m_CapturePull.HasTimedOut())
		{
			Print(string.Format("BB_DockCouplerComponent: capture gave up with the pins %1 m apart; it tries again in %2 s", gap, CAPTURE_RETRY_SECONDS), LogLevel.WARNING);
			EndCapture();
			m_fNextAttempt = m_fElapsed + CAPTURE_RETRY_SECONDS;
		}
	}

	protected void EndCapture()
	{
		if (m_CaptureFilter && BodiesExist(m_CaptureSource, m_CaptureTarget))
			m_CaptureFilter.Destroy();
		m_CaptureFilter = null;
		m_CapturePull = null;
		m_CaptureSource = null;
		m_CaptureTarget = null;
	}

	void StepReset(float timeSlice)
	{
		if (!m_ResetPull)
			return;

		float gap = m_ResetPull.Step(timeSlice);
		if (gap < 0 || m_ResetPull.HasTimedOut())
		{
			Print(string.Format("BB_DockCouplerComponent: reset gave up with the pins %1 m apart", gap), LogLevel.NORMAL);
			EndReset(false);
			return;
		}

		if (m_Joint && !m_bBroken)
		{
			if (m_iBreakMonitorSteps >= 2 || m_Solver.HingeBreakImpulse() < 0)
				EndReset(true);
			return;
		}

		// Do not accept a reset already outside the separation threshold.
		float seatTolerance = m_Solver.GetConnectionTolerance();
		if (m_Solver.GetBreakSeparation() > 0)
			seatTolerance = Math.Min(seatTolerance, m_Solver.GetBreakSeparation());
		if (m_bBroken && !m_bBreakPending && m_ResetPull.IsRampDone() && gap <= seatTolerance)
			Unlatch();
	}

	protected void EndReset(bool joined)
	{
		m_ResetPull = null;
		BB_DockClevisComponent clevis = m_ResettingClevis;
		m_ResettingClevis = null;
		if (!joined && !m_Joint && !m_bBroken)
		{
			m_bBroken = true;
			if (FindSolver())
				m_Solver.MarkHingeBroken();
		}

		if (clevis)
			clevis.FinishReset(joined);
	}

	protected Physics6DOFJoint CreateLeverStop(IEntity source, IEntity target, vector sourcePin[4], vector targetPin[4], vector offset, vector travel)
	{
		vector sourceFrame[4], targetFrame[4];
		Math3D.MatrixCopy(sourcePin, sourceFrame);
		Math3D.MatrixCopy(targetPin, targetFrame);
		sourceFrame[3] = sourcePin[3] + sourcePin[0] * offset[0] + sourcePin[1] * offset[1] + sourcePin[2] * offset[2];
		targetFrame[3] = targetPin[3] + targetPin[0] * offset[0] + targetPin[1] * offset[1] + targetPin[2] * offset[2];
		Physics6DOFJoint joint = PhysicsJoint.Create6DOF(source, target, sourceFrame, targetFrame, m_Solver.DisablesDockCollision(), -1);
		if (joint)
		{
			joint.SetAngularLimits("1 1 1", "-1 -1 -1");
			joint.SetLinearLimits(-travel, travel);
		}
		return joint;
	}

	protected void SetPinLimits(Physics6DOFJoint pin)
	{
		pin.SetLinearLimits(vector.Zero, vector.Zero);
		pin.SetAngularLimits("1 1 1", "-1 -1 -1");
	}

	protected bool IsInUnbreakableTime()
	{
		return GetOwner().GetWorld().GetWorldTime() < m_Solver.GetUnbreakableTime() * 1000;
	}

	// Native joints cannot change break impulse, so replace the pin once grace time expires.
	void EndUnbreakableTime()
	{
		if (!m_bPinUnbreakable || m_bBroken || !m_Joint || IsInUnbreakableTime())
			return;

		if (!m_SourceDock || m_SourceDock.IsDeleted() || !m_ConnectedDock || m_ConnectedDock.IsDeleted())
			return;
		Physics sourcePhysics = m_SourceDock.GetPhysics();
		Physics targetPhysics = m_ConnectedDock.GetPhysics();
		if (!sourcePhysics || !targetPhysics)
			return;

		vector sourceFrame[4], targetFrame[4];
		GetOwner().GetLocalTransform(sourceFrame);
		Math3D.MatrixCopy(sourceFrame, targetFrame);
		targetFrame[3] = Vector(sourceFrame[3][0], sourceFrame[3][1], m_Solver.GetTargetEndZ()) - targetPhysics.GetCenterOfMass();
		sourceFrame[3] = sourceFrame[3] - sourcePhysics.GetCenterOfMass();
		Physics6DOFJoint pin = PhysicsJoint.Create6DOF(m_SourceDock, m_ConnectedDock, sourceFrame, targetFrame, m_Solver.DisablesDockCollision(), m_Solver.HingeBreakImpulse());
		if (!pin)
		{
			Print(string.Format("BB_DockCouplerComponent: could not give the hinge between %1 and %2 its break impulse; it stays unbreakable", m_SourceDock.GetName(), m_ConnectedDock.GetName()), LogLevel.WARNING);
			return;
		}

		SetPinLimits(pin);
		m_Joint.Destroy();
		m_Joint = pin;
		m_bPinUnbreakable = false;
		m_iBreakMonitorSteps = 0;
		m_fSeparatedTime = 0;
		Print(string.Format("BB_DockCouplerComponent: the hinge between %1 and %2 can break from now on", m_SourceDock.GetName(), m_ConnectedDock.GetName()), LogLevel.NORMAL);
	}

	// Call only while both bodies exist.
	protected void DestroyJoints()
	{
		if (m_PitchStop)
			m_PitchStop.Destroy();
		if (m_TransverseStop)
			m_TransverseStop.Destroy();
		if (m_Joint)
			m_Joint.Destroy();
		m_PitchStop = null;
		m_TransverseStop = null;
		m_Joint = null;
	}

	bool QueueNativeBreak(IEntity other)
	{
		if (m_bBroken || !m_Joint || other != m_ConnectedDock)
			return false;
		m_bBroken = true;
		m_bBreakPending = true;
		m_bLoadBreak = true;
		m_sBreakReason = "native callback";
		return true;
	}

	// Finite-impulse pins can release without JOINTBREAK; persistent authored pin separation detects it.
	bool DetectSeparatedPin(float timeSlice)
	{
		if (m_bBroken || !m_Joint || !m_SourceDock || m_SourceDock.IsDeleted() || !m_ConnectedDock || m_ConnectedDock.IsDeleted())
			return false;
		// FRAME creates the pin before the native solver has seated it.
		if (m_iBreakMonitorSteps < 2)
		{
			m_iBreakMonitorSteps++;
			return false;
		}
		if (m_bPinUnbreakable)
		{
			m_fSeparatedTime = 0;
			return false;
		}
		Physics sourcePhysics = m_SourceDock.GetPhysics();
		Physics targetPhysics = m_ConnectedDock.GetPhysics();
		if (!sourcePhysics || !targetPhysics)
			return false;
		vector sourceModel[4], targetModel[4], local[4], targetLocal[4], sourcePin[4], targetPin[4];
		ModelTransform(sourcePhysics, sourceModel);
		ModelTransform(targetPhysics, targetModel);
		GetOwner().GetLocalTransform(local);
		Math3D.MatrixCopy(local, targetLocal);
		targetLocal[3][2] = m_Solver.GetTargetEndZ();
		Math3D.MatrixMultiply4(sourceModel, local, sourcePin);
		Math3D.MatrixMultiply4(targetModel, targetLocal, targetPin);
		float separation = vector.Distance(sourcePin[3], targetPin[3]);
		if (separation <= m_Solver.GetBreakSeparation())
		{
			m_fSeparatedTime = 0;
			return false;
		}

		m_fSeparatedTime += timeSlice;
		if (m_fSeparatedTime < m_Solver.GetBreakHoldTime() || !QueueNativeBreak(m_ConnectedDock))
			return false;
		m_sBreakReason = string.Format("centre pin separated %1 m for %2 s", separation, m_fSeparatedTime);
		return true;
	}

	// Mutate constraints in SIMULATE, outside the JOINTBREAK callback.
	void ProcessPendingBreak()
	{
		if (!m_bBreakPending)
			return;
		m_bBreakPending = false;
		if (HaveBodies(m_SourceDock, m_ConnectedDock))
		{
			vector model[4], local[4], pin[4];
			ModelTransform(m_SourceDock.GetPhysics(), model);
			GetOwner().GetLocalTransform(local);
			Math3D.MatrixMultiply4(model, local, pin);
			DestroyJoints();
			Print(string.Format("BB_DockCouplerComponent: hinge broke between %1 and %2 (%3); all hinge constraints released", m_SourceDock.GetName(), m_ConnectedDock.GetName(), m_sBreakReason), LogLevel.NORMAL);
			if (m_Solver)
				m_Solver.PlayBreakEffects(pin[3], model[0]);
		}
		if (m_bLoadBreak)
		{
			foreach (BB_DockClevisComponent clevis : m_aClevises)
			{
				if (clevis)
					clevis.BreakUnderLoad();
			}
		}
		m_Joint = null;
		m_TransverseStop = null;
		m_PitchStop = null;
		m_SourceDock = null;
		m_ConnectedDock = null;
	}

	protected bool FilterDock(notnull IEntity entity)
	{
		if (entity == GetOwner().GetParent() || !entity.FindComponent(BuoyancyComponent) || !entity.FindComponent(BB_DockJointSolverComponent))
			return false;
		Physics physics = entity.GetPhysics();
		return physics && physics.IsDynamic();
	}

	// Share opposite turns by mass and cancel pin slip, preserving linear momentum.
	// This assumes the docks share one hull shape; neighbouring hinges still carry the shear.
	void ApplyHullPitchStop(float timeSlice)
	{
		if (m_bBroken || !m_Joint || !m_ConnectedDock || m_ConnectedDock.IsDeleted() || timeSlice <= 0)
			return;
		IEntity source = GetOwner().GetParent();
		if (!source)
			return;
		Physics a = source.GetPhysics();
		Physics b = m_ConnectedDock.GetPhysics();
		if (!a || !b || !a.IsDynamic() || !b.IsDynamic())
			return;
		float totalMass = a.GetMass() + b.GetMass();
		if (totalMass <= 0)
			return;

		vector am[4], bm[4], relative[4];
		a.GetDirectWorldTransform(am);
		b.GetDirectWorldTransform(bm);
		Math3D.MatrixInvMultiply4(am, bm, relative);
		// Positive relative pitch closes the hull bottoms.
		float pitch = Math.Atan2(relative[1][2], relative[1][1]);
		float lower = -m_Solver.GetTopPitchLimitRadians();
		float upper = m_Solver.GetBottomPitchLimitRadians();
		vector axis = am[0];
		vector av = a.GetAngularVelocity();
		vector bv = b.GetAngularVelocity();
		float speed = vector.Dot(bv - av, axis);
		float desired = Math.Clamp(speed, (lower - pitch) / timeSlice, (upper - pitch) / timeSlice);
		// Recover overshoot gently without slowing motion back inside the limits.
		if (pitch < lower)
			desired = Math.Max(speed, (lower - pitch) * 0.2 / timeSlice);
		else if (pitch > upper)
			desired = Math.Min(speed, (upper - pitch) * 0.2 / timeSlice);
		if (Math.AbsFloat(desired - speed) < 0.000001)
			return;

		vector turnA = axis * ((speed - desired) * b.GetMass() / totalMass);
		vector turnB = axis * ((desired - speed) * a.GetMass() / totalMass);
		vector model[4], local[4], pin[4];
		ModelTransform(a, model);
		GetOwner().GetLocalTransform(local);
		Math3D.MatrixMultiply4(model, local, pin);
		vector pinSlip = SCR_Math3D.Cross(turnB, pin[3] - bm[3]) - SCR_Math3D.Cross(turnA, pin[3] - am[3]);
		a.SetAngularVelocity(av + turnA);
		b.SetAngularVelocity(bv + turnB);
		a.SetVelocity(a.GetVelocity() + pinSlip * (b.GetMass() / totalMass));
		b.SetVelocity(b.GetVelocity() - pinSlip * (a.GetMass() / totalMass));
	}

	override void OnDelete(IEntity owner)
	{
		m_ResetPull = null;
		m_ResettingClevis = null;
		EndCapture();
		if (m_Joint && BodiesExist(m_SourceDock, m_ConnectedDock))
			DestroyJoints();
		m_Joint = null;
		m_TransverseStop = null;
		m_PitchStop = null;
		m_SourceDock = null;
		m_ConnectedDock = null;
		s_aCouplers.RemoveItem(this);
		super.OnDelete(owner);
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Every setting of this dock's +Z hinge connection: fit, travel limits, breaking, solver and break effects. The dock whose +Z end owns the seam supplies these settings; its neighbour's are not read for that seam. The BB_DockCouplerComponent on the central pin marker child reads them. Set before Play.")]
class BB_DockJointSolverComponentClass : BB_DockHingeSettingsComponentClass {}

class BB_DockJointSolverComponent : BB_DockHingeSettingsComponent
{
	[RplProp(onRplName: "OnHingeBrokenChanged")]
	protected bool m_bHingeBroken;

	protected bool m_bBreakEffectsPlayed;
	protected BB_DockCouplerComponent m_Coupler;

	float GetSettleTime() { return m_fSettleTime; }
	float GetReach() { return m_fReach; }
	float GetProbeDrop() { return m_fProbeDrop; }
	float GetTargetEndZ() { return m_fTargetEndZ; }
	float GetConnectionTolerance() { return m_fConnectionTolerance; }
	float GetAlignmentTolerance() { return m_fAlignmentTolerance; }
	float GetCaptureDistance() { return Math.Max(0, m_fCaptureDistance); }
	float GetCaptureAngle() { return Math.Max(0, m_fCaptureAngle); }
	float GetCaptureTime() { return m_fCaptureTime; }
	vector GetTravelLimitsRadians() { return Vector(Math.Max(0, m_fPitchLimit), Math.Max(0, m_fYawLimit), Math.Max(0, m_fRollLimit)) * Math.DEG2RAD; }
	bool HullPitchStopEnabled() { return m_bEnableHullPitchStop; }
	float GetBottomPitchLimitRadians() { return Math.Max(0, m_fBottomPitchLimit) * Math.DEG2RAD; }
	float GetTopPitchLimitRadians() { return Math.Max(0, m_fTopPitchLimit) * Math.DEG2RAD; }
	float GetBreakSeparation() { return m_fBreakSeparation; }
	float GetBreakHoldTime() { return m_fBreakHoldTime; }
	float GetUnbreakableTime() { return m_fUnbreakableTime; }
	float GetStopLeverLength() { return m_fStopLeverLength; }
	bool DisablesDockCollision() { return m_bDisableDockCollision; }
	bool IsHingeBroken() { return m_bHingeBroken; }
	float GetPinOffset() { return m_fPinOffset; }
	float HingeBreakImpulse()
	{
		if (m_fBreakImpulse <= 0)
			return -1;
		return m_fBreakImpulse;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!SCR_Global.IsEditMode() && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.SIMULATE | EntityEvent.JOINTBREAK);
	}

	protected void FindCoupler(IEntity owner)
	{
		if (!m_Coupler)
			m_Coupler = BB_DockCouplerComponent.FindOnDock(owner);
	}

	override void OnDelete(IEntity owner)
	{
		BB_DockCouplerComponent.ReleaseJointsOn(owner);
		super.OnDelete(owner);
	}

	override void EOnJointBreak(IEntity owner, IEntity other)
	{
		if (Replication.IsClient() || m_bHingeBroken)
			return;
		FindCoupler(owner);
		if (!m_Coupler || !m_Coupler.QueueNativeBreak(other))
			return;
		MarkHingeBroken();
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		BB_DockConfigurationComponent.Apply(owner);
		FindCoupler(owner);
		if (!m_Coupler)
			return;
		m_Coupler.EndUnbreakableTime();
		if (!m_bHingeBroken && m_fBreakImpulse > 0 && m_Coupler.DetectSeparatedPin(timeSlice))
			MarkHingeBroken();
		m_Coupler.ProcessPendingBreak();
		m_Coupler.StepReset(timeSlice);
		m_Coupler.StepCapture(timeSlice);
		if (m_bEnableHullPitchStop && !m_bHingeBroken)
			m_Coupler.ApplyHullPitchStop(timeSlice);
	}

	void MarkHingeBroken()
	{
		if (m_bHingeBroken)
			return;

		m_bHingeBroken = true;
		Replication.BumpMe();
	}

	void ClearHingeBroken()
	{
		m_bBreakEffectsPlayed = false;
		if (!m_bHingeBroken)
			return;

		m_bHingeBroken = false;
		Replication.BumpMe();
	}

	void OnHingeBrokenChanged()
	{
		if (!m_bHingeBroken)
			m_bBreakEffectsPlayed = false;
	}

	void PlayBreakEffects(vector centerWorld, vector transverseAxisWorld)
	{
		if (Replication.IsClient() || m_bBreakEffectsPlayed)
			return;

		m_bBreakEffectsPlayed = true;
		PlayBreakEffectsLocal(centerWorld, transverseAxisWorld);
		Rpc(RpcDo_BreakEffects, centerWorld, transverseAxisWorld);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_BreakEffects(vector centerWorld, vector transverseAxisWorld)
	{
		if (m_bBreakEffectsPlayed)
			return;

		m_bBreakEffectsPlayed = true;
		PlayBreakEffectsLocal(centerWorld, transverseAxisWorld);
	}

	// Absolute break positions keep transient effects fixed while the hulls move.
	protected void PlayBreakEffectsLocal(vector centerWorld, vector transverseAxisWorld)
	{
		BB_DockConfigurationComponent.Apply(GetOwner());
		if (!m_BreakEffect)
			return;

		vector axis = transverseAxisWorld;
		if (axis.LengthSq() < 0.000001)
			axis = Vector(1, 0, 0);
		axis.Normalize();

		m_BreakEffect.PlayParticle(centerWorld - axis * m_fPinOffset);
		m_BreakEffect.PlayParticle(centerWorld + axis * m_fPinOffset);
		m_BreakEffect.PlaySound(GetOwner().GetWorld(), centerWorld);
	}

}
