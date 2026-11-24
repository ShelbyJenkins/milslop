//! Restraint line state. Local attachment coordinates are relative to the moored body.
class PM_MooringLineState
{
	int m_iLineIndex;
	vector m_vEye;
	vector m_vLead;
	vector m_vMouth;
	PM_MooringSocketComponent m_Socket;
	bool m_bSocketReleased;
	PM_CableFittingComponent m_Point;
	float m_fMouthDistance;
	float m_fAnchorDistance;
	float m_fAnchorAngle;
	PM_EMooringAnchorMode m_eAnchorMode;
	string m_sAnchorName;
	IEntity m_AnchorMarker;
	bool m_bDynamicAnchor;
	float m_fFastenerBreakStretch;
	//! Null for a fixed world endpoint; otherwise m_vAnchorInBody follows this body.
	IEntity m_AnchorBody;
	vector m_vAnchorInBody;
	vector m_vAnchor;
	float m_fRestLength;
	float m_fStretch;
	float m_fTension;
	//! Cleared for a new deployment or reset; first-contact consumers may regularize one catch.
	bool m_bHasPulled;
	vector m_vDragVelocity;
	float m_fBreakStrengthChangePercent;
	bool m_bSnapped;
	//! Integrated load consumes one exponential budget, independent of step rate.
	float m_fDamageHazardRemaining;
	//! Includes rotation, measured from each impulse because the API exposes no inertia.
	float m_fInverseMassAlongLine;
	//! Fastener's original mouth: anchor-body space for moving endpoints, world space otherwise.
	vector m_vSeat;
	bool m_bResetting;
	float m_fResetElapsed;
	float m_fWinchFromLength;
	bool m_bUnfastened;
	vector m_vTrack;
	float m_fSlideTravel;
	bool m_bPinsOnBody;
	float m_fPinBreakImpulse;
	float m_fPinPlay;
	PhysicsJoint m_Pin;
	int m_iPinMate = -1;
	vector m_vPinWorld;
	float m_fSeatHeight;

	bool IsFastener()
	{
		return m_eAnchorMode == PM_EMooringAnchorMode.FASTENER;
	}

	//! What logs call this line.
	string GetKindName()
	{
		if (IsFastener())
			return "fastener";
		return "line";
	}
}

//! Local cable presentation, independent of the server's restraint solver.
class PM_MooringRope
{
	IEntity m_Anchor;
	PhysicsRopeComponent m_Rope;
	IEntity m_HeadBody;
	bool m_bWaitingForAnchor;
	//! Local frame time; -1 while pinned.
	float m_fReleasedAt = -1;
	bool m_bSnapped;
	bool m_bWinchIn;
	float m_fWinchFromLength;
	float m_fWinchStartedAt;
	float m_fWinchPullTime;
}

[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Cable restraints from direct PM_MooringPoint children to terrain or named anchors. Moving endpoints pull both bodies; local ropes display the server's endpoints and lengths.")]
class PM_MooringComponentClass : PM_MooringSettingsComponentClass
{
}

//! Server owns endpoints, fixed rest lengths, forces and breaks. Body replication belongs
//! to the consumer. Clients wait for moving endpoints to stream in; visual ropes add no forces.
//! Fittings remain after a break and reconnect through a wrench reset.
class PM_MooringComponent : PM_MooringSettingsComponent
{
	//! Wire row: world anchor xyz, body-local mouth xyz, rest length, line index.
	static const int ROPE_STRIDE = 8;
	static const int MAX_LINES = 32;
	static const float DRAW_DISTANCE = 300;
	//! Stagger socket solves across physics steps (server) or frames (client).
	static const int SWIVEL_INTERVAL = 4;
	//! Trace from above a mouth embedded in a deck or terrain.
	static const float FASTENER_TRACE_BACKOFF = 0.5;
	static const float PLACEMENT_REACH = 3;
	static const float PLACEMENT_TIMEOUT = 2;
	//! Hull columns close enough to catch an obstacle that stops a character.
	static const float HULL_COLUMN_SPACING = 0.25;
	//! Leave room for convex contact margins before fixing the body with joints.
	static const float HULL_CLEARANCE = 0.12;
	//! The mesh's static-layer triangles never touch terrain or static obstacles, so it only has to clear them to the eye.
	static const float MESH_CLEARANCE = 0.02;

	[RplProp(onRplName: "OnRopeLinesChanged")]
	protected ref array<float> m_aRopeLines = {};
	static const float ANCHOR_SNAPSHOT_INTERVAL = 0.1;
	protected float m_fNextAnchorSnapshot;
	protected float m_fAnchorSnapshotReceivedAt;
	protected ref array<vector> m_aVisualAnchorStarts = {};
	protected ref array<vector> m_aVisualAnchorTargets = {};
	//! Parallel wire rows. Moving endpoints use body IDs and local offsets, not scene names.
	[RplProp()]
	protected ref array<RplId> m_aRopeAnchorBodyIds = {};
	[RplProp()]
	protected ref array<vector> m_aRopeAnchorInBody = {};
	[RplProp()]
	protected ref array<bool> m_aRopeMovingAnchors = {};
	protected bool m_bRopeDataRecorded;
	protected bool m_bWarnedManualAnchor;
	protected float m_fNextAnchorAttempt;

	static const float SNAP_DISTANCE_INTERVAL = 1;

	//! One bit per line; reset clears it.
	[RplProp(onRplName: "OnSnappedLinesChanged")]
	protected int m_iSnappedLines;

	//! One bit per line whose point the server saw deleted. A joining client no longer has that child, so the
	//! line keeps its number and the points after it keep theirs.
	[RplProp()]
	protected int m_iDeletedPoints;

	protected ref array<ref PM_MooringLineState> m_aStates = {};
	protected ref array<IEntity> m_aPoints = {};
	protected bool m_bPointsRead;
	//! Resettable fittings keep simulation active after all lines break.
	protected bool m_bHasFittings;
	protected float m_fNextSnapDistanceCheck;
	protected DamageManagerComponent m_DamageManager;
	protected float m_fSimulatedTime;
	protected float m_fLogTime;
	protected int m_iDamageSnaps;
	protected bool m_bAnchored;
	protected bool m_bMoored;
	protected bool m_bPlaced;
	protected bool m_bWarnedUnseated;
	//! Set on a client until its copy of the body stops simulating.
	protected bool m_bHoldClientCopy;
	//! Static obstacles the placement query found under the hull.
	protected ref array<IEntity> m_aHullObstacles = {};
	//! Captured once on the authority. Never follows the dock or the animated ocean.
	protected bool m_bHasWaterReference;
	protected vector m_WaterReference[4];
	//! Keep the placed pose while scenario configuration resolves after world initialization.
	protected vector m_InitialTransform[4];
	protected bool m_bHasInitialTransform;
	protected bool m_bSettingsInitialized;

	protected ref array<ref PM_MooringRope> m_aRopes = {};
	protected ref array<vector> m_aPendingSnapEffects = {};
	protected bool m_bRopesSpawned;
	protected float m_fFrameTime;
	protected int m_iSwivelTick;
	protected bool m_bShowsVisuals;

	//! Moorings holding a pin to a moving body, so that body's deletion can release the pin first.
	protected static ref array<PM_MooringComponent> s_aPinHolders = {};

	//! Ordinary moorings live on the body. A boat anchor assembly supplies its parent body instead.
	protected IEntity GetMooringBody()
	{
		return GetOwner();
	}

	protected int GetSimulationEventMask()
	{
		return EntityEvent.SIMULATE;
	}

	//! A consumer may solve a reduced force span while keeping the full physical cable for visuals.
	protected vector GetCableForceSpan(PM_MooringLineState state, vector span)
	{
		return span;
	}

	//! Force reach can differ from payout; reset and break strain still retain the physical length.
	protected float GetCableForceRestLength(PM_MooringLineState state, float physicalRestLength)
	{
		return physicalRestLength;
	}

	//! Force leverage can differ from the real fitting without moving its cable or joint.
	protected vector GetCableForcePoint(Physics physics, PM_MooringLineState state, vector mouth)
	{
		return mouth;
	}

	//! A first-contact load estimate may use an authored response window, never for integration.
	protected float GetCableLoadStep(PM_MooringLineState state, float stretchingSpeed, float nativeDt)
	{
		return nativeDt;
	}

	protected float GetCableLoadExtension(PM_MooringLineState state, float loadedExtension, float stretchingSpeed, float nativeDt, float loadStep)
	{
		return loadedExtension;
	}

	//! Use the same implicit spring/damper load on the authority and owner prediction.
	protected float SolveCableLoad(PM_MooringLineState state, float stretchingSpeed, float timeSlice, bool breaksByStretch, float breakExtension, out float loadedExtension, out float loadStep)
	{
		loadStep = GetCableLoadStep(state, stretchingSpeed, timeSlice);
		float denominator = 1 + (m_fDamping * loadStep + m_fStiffness * loadStep * loadStep) * state.m_fInverseMassAlongLine;
		loadedExtension = GetCableLoadExtension(state, state.m_fStretch, stretchingSpeed, timeSlice, loadStep);
		if (breaksByStretch)
			loadedExtension = Math.Min(loadedExtension, breakExtension);
		state.m_fTension = Math.Max(0, (m_fStiffness * (loadedExtension + stretchingSpeed * loadStep) + m_fDamping * stretchingSpeed) / denominator);
		return denominator;
	}

	protected float GetAssignedCableLength(PM_MooringLineState state, vector referenceMouth, vector anchor)
	{
		return Math.Max(0.01, vector.Distance(referenceMouth, anchor) + m_fSlack);
	}

	protected vector GetAutomaticAnchorDirection(PM_MooringLineState state, vector referenceWorld[4])
	{
		vector outward = referenceWorld[0] * state.m_vLead[0] + referenceWorld[2] * state.m_vLead[2];
		outward[1] = 0;
		if (outward.LengthSq() < 0.000001)
			outward = referenceWorld[0];
		outward.Normalize();
		float angle = Math.Clamp(state.m_fAnchorAngle, 0, 90) * Math.DEG2RAD;
		return outward * Math.Cos(angle) + Vector(0, -Math.Sin(angle), 0);
	}

	//! Opted into by boat assemblies, never permanent docks or manual body-to-body cables.
	protected float GetGroundAnchorMass(PM_MooringLineState state) { return 0; }
	protected float GetGroundAnchorHoldingForce(PM_MooringLineState state) { return 0; }
	protected bool IsLineTemporarilySlack(PM_MooringLineState state) { return false; }

	protected bool CanPredictFixedLine(PM_MooringLineState state)
	{
		return state.m_eAnchorMode == PM_EMooringAnchorMode.AUTO_TERRAIN;
	}

	//! An operated attachment may predict a fixed cable on its boat's owner proxy.
	//! Endpoint motion, deployment, damage and breaking remain entirely authoritative.
	//! These states are local to prediction and never replace the presentation/server states.
	protected void PredictFixedGroundAnchorForces(IEntity body, float timeSlice, notnull array<ref PM_MooringLineState> predictedStates)
	{
		Physics physics = body.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetSimulationState() != SimulationState.SIMULATION || physics.GetMass() <= 0 || timeSlice <= 0)
			return;
		InitializeSettings();
		if (!m_bPointsRead && !CollectPoints(body))
			return;
		predictedStates.Resize(m_aStates.Count());
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector centerOfMass = physics.GetCenterOfMass();
		float pointInverseMass = 1 / physics.GetMass();
		for (int at = 0; at + ROPE_STRIDE <= m_aRopeLines.Count(); at += ROPE_STRIDE)
		{
			int line = m_aRopeLines[at + 7];
			int row = at / ROPE_STRIDE;
			if (line < 0 || line >= m_aStates.Count())
				continue;
			if (row >= m_aRopeMovingAnchors.Count() || IsMovingRope(row) || IsLineSnapped(line))
			{
				predictedStates[line] = null;
				continue;
			}
			if (line >= m_aPoints.Count() || !m_aPoints[line] || m_aPoints[line].IsDeleted())
			{
				predictedStates[line] = null;
				continue;
			}
			PM_MooringLineState authored = m_aStates[line];
			if (!CanPredictFixedLine(authored) || !authored.m_Point || authored.m_Point.IsDestroyed() || authored.m_Point.IsResetting())
			{
				predictedStates[line] = null;
				continue;
			}
			PM_MooringLineState state = predictedStates[line];
			if (!state || state.m_Point != authored.m_Point)
			{
				state = new PM_MooringLineState();
				state.m_iLineIndex = line;
				state.m_eAnchorMode = authored.m_eAnchorMode;
				state.m_Point = authored.m_Point;
				predictedStates[line] = state;
			}
			state.m_vAnchor = Vector(m_aRopeLines[at], m_aRopeLines[at + 1], m_aRopeLines[at + 2]);
			state.m_vMouth = Vector(m_aRopeLines[at + 3], m_aRopeLines[at + 4], m_aRopeLines[at + 5]);
			state.m_fRestLength = m_aRopeLines[at + 6];
			vector mouth = PointInWorld(transform, state.m_vMouth - centerOfMass);
			vector forcePoint = GetCableForcePoint(physics, state, mouth);
			vector toAnchor = GetCableForceSpan(state, state.m_vAnchor - mouth);
			float distance = toAnchor.Length();
			float forceRestLength = GetCableForceRestLength(state, state.m_fRestLength);
			state.m_fStretch = distance - forceRestLength;
			state.m_fTension = 0;
			if (IsLineTemporarilySlack(state))
				continue;
			if (state.m_fRestLength <= 0)
				continue;
			if (state.m_fStretch <= 0 || distance < 0.001)
				continue;
			vector direction = toAnchor / distance;
			float stretchingSpeed = vector.Dot(-physics.GetVelocityAt(forcePoint), direction);
			state.m_fInverseMassAlongLine = Math.Max(pointInverseMass, state.m_fInverseMassAlongLine);
			float breakExtension = CableBreakExtension(state);
			bool strainExceeded = m_fBreakStrain > 0 && state.m_fStretch > breakExtension;
			float loadedExtension, loadStep;
			SolveCableLoad(state, stretchingSpeed, timeSlice, m_fBreakStrain > 0, breakExtension, loadedExtension, loadStep);
			if (strainExceeded)
				state.m_fTension = Math.Min(state.m_fTension, Math.Max(0, m_fStiffness * breakExtension));
			// Replicated ground snapshots may lag dragging. Bound their reaction instead of
			// creating a second virtual anchor or deciding a client-side mechanical break.
			if (m_fBreakTension > 0)
				state.m_fTension = Math.Min(state.m_fTension, m_fBreakTension);
			vector horizontalDirection = direction;
			horizontalDirection[1] = 0;
			float horizontalFraction = horizontalDirection.Length();
			if (GetGroundAnchorMass(state) > 0 && horizontalFraction > 0.001)
				state.m_fTension = Math.Min(state.m_fTension, GetGroundAnchorHoldingForce(state) / horizontalFraction);
			float lineImpulse = state.m_fTension * timeSlice;
			if (lineImpulse > 0)
			{
				physics.ApplyImpulseAt(forcePoint, direction * lineImpulse);
				state.m_bHasPulled = true;
				float speedChange = stretchingSpeed - vector.Dot(-physics.GetVelocityAt(forcePoint), direction);
				if (speedChange > 0.0001)
					state.m_fInverseMassAlongLine = Math.Max(pointInverseMass, speedChange / lineImpulse);
			}
		}
	}

	//! Solve a horizontal virtual mass against Coulomb seabed resistance, coupled implicitly
	//! to the same cable spring. The fixed-anchor trial is checked for breaking first.
	protected void SolveGroundAnchorDrag(PM_MooringLineState state, vector direction, float stretchingSpeed, float denominator, float loadedExtension, float loadStep, float timeSlice, out vector dragVelocity, out vector dragMovement)
	{
		dragVelocity = state.m_vDragVelocity;
		dragMovement = vector.Zero;
		float anchorMass = GetGroundAnchorMass(state);
		if (anchorMass <= 0)
			return;
		vector towardBoat = -direction;
		towardBoat[1] = 0;
		float horizontalFraction = towardBoat.Length();
		if (horizontalFraction < 0.001)
		{
			dragVelocity = vector.Zero;
			return;
		}
		towardBoat /= horizontalFraction;
		float oldSpeed = Math.Max(0, vector.Dot(state.m_vDragVelocity, towardBoat));
		float holdingForce = GetGroundAnchorHoldingForce(state);
		float cableRate = (m_fDamping + m_fStiffness * loadStep) / denominator;
		// Remove the previous anchor velocity to recover the boat-only trial load.
		float boatStretchingSpeed = stretchingSpeed - vector.Dot(state.m_vDragVelocity, direction);
		float fixedTension = Math.Max(0, (m_fStiffness * loadedExtension + (m_fDamping + m_fStiffness * loadStep) * boatStretchingSpeed) / denominator);
		float stepOverMass = timeSlice / anchorMass;
		float speed = Math.Max(0, (oldSpeed + stepOverMass * (horizontalFraction * fixedTension - holdingForce)) / (1 + stepOverMass * cableRate * horizontalFraction * horizontalFraction));
		// Never drag past the boat's horizontal position, even on an unusually long step.
		float horizontalDistance = (GetCableForceRestLength(state, state.m_fRestLength) + state.m_fStretch) * horizontalFraction;
		speed = Math.Min(speed, horizontalDistance / timeSlice);
		state.m_fTension = Math.Max(0, fixedTension - cableRate * horizontalFraction * speed);
		dragVelocity = towardBoat * speed;
		dragMovement = dragVelocity * timeSlice;
	}

	int CountIntactLines()
	{
		int intact;
		foreach (PM_MooringLineState state : m_aStates)
		{
			if (!state.m_bSnapped)
				intact++;
		}
		return intact;
	}

	//! Server: the point has a live line attached to its anchor, including a terrain fastener.
	bool IsPointAttached(IEntity pointEntity)
	{
		if (!m_bAnchored)
			return false;
		int index = FindLineIndexForPoint(pointEntity);
		if (index < 0 || index >= m_aStates.Count())
			return false;
		PM_MooringLineState state = m_aStates[index];
		return !state.m_bSnapped && !state.m_bUnfastened && (!state.m_bDynamicAnchor || (state.m_AnchorBody && !state.m_AnchorBody.IsDeleted()));
	}

	//! Server: the moving body an attached point holds, or null for terrain, a static body or a detached point.
	IEntity GetPointAnchorBody(IEntity pointEntity)
	{
		if (!IsPointAttached(pointEntity))
			return null;
		return m_aStates[FindLineIndexForPoint(pointEntity)].m_AnchorBody;
	}

	//! Exponential failure budget drawn once per intact cable.
	protected float NewDamageHazardBudget()
	{
		return -Math.Log(Math.RandomFloat(0.000001, 1));
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;

		// Clients follow the server's snaps; a server that renders draws its own ropes and
		// fittings too. A dedicated server only solves the swivels the spring needs.
		if (Replication.IsClient() || !System.IsConsoleApp())
			SetEventMask(owner, EntityEvent.FRAME);

		if (Replication.IsClient())
		{
			m_bHoldClientCopy = true;
			return;
		}

		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			Print("PM_MooringComponent: " + owner.GetName() + " has no dynamic physics body, so it is not moored", LogLevel.WARNING);
			return;
		}

		m_DamageManager = DamageManagerComponent.Cast(owner.FindComponent(DamageManagerComponent));
		owner.GetWorldTransform(m_InitialTransform);
		m_bHasInitialTransform = true;
		// Read the complete nested prefab hierarchy on the first simulation step.
		SetEventMask(owner, GetSimulationEventMask());
	}

	//! Consumers can supply scenario overrides without making Physics Moorings depend on them.
	protected void ResolveSettings(IEntity owner)
	{
	}

	//! First runtime step: every placed configurator now exists. The original pose still owns the datum.
	void InitializeSettings()
	{
		if (m_bSettingsInitialized || SCR_Global.IsEditMode())
			return;
		m_bSettingsInitialized = true;
		IEntity owner = GetOwner();
		ResolveSettings(owner);
		if (!Replication.IsClient() && m_bHasInitialTransform)
			CaptureWaterReference(owner);
	}

	//! Read direct assembly children after their hierarchy exists; offsets are body-local.
	protected bool CollectPoints(IEntity owner)
	{
		m_bHasFittings = false;
		m_aStates.Clear();
		m_aPoints.Clear();
		IEntity child = GetOwner().GetChildren();
		while (child)
		{
			PM_CableFittingComponent point = PM_CableFittingComponent.Cast(child.FindComponent(PM_CableFittingComponent));
			while (point && m_aStates.Count() < MAX_LINES && IsPointDeleted(m_aStates.Count()))
				AddDeletedLine();
			if (point && m_aStates.Count() >= MAX_LINES)
			{
				Print(string.Format("PM_MooringComponent: %1 has more than %2 mooring points; the rest are not read", owner.GetName(), MAX_LINES), LogLevel.WARNING);
				break;
			}

			if (point)
			{
				if (point.HasHealth())
					m_bHasFittings = true;
				vector local[4];
				TransformInBody(child, owner, local);
				PM_MooringLineState state = new PM_MooringLineState();
				state.m_iLineIndex = m_aStates.Count();
				state.m_Point = point;
				state.m_vEye = local[3];
				state.m_vLead = LeadAndMouthOfPoint(child, owner, point, local, state.m_vMouth);
				state.m_eAnchorMode = PM_EMooringAnchorMode.MANUAL;
				PM_MooringPointComponent anchor = PM_MooringPointComponent.Cast(point);
				if (anchor)
				{
					state.m_fMouthDistance = anchor.GetMouthDistance();
					state.m_fAnchorDistance = anchor.GetAnchorDistance();
					state.m_fAnchorAngle = anchor.GetAnchorAngle();
					state.m_eAnchorMode = anchor.GetAnchorMode();
					state.m_sAnchorName = anchor.GetAnchorName();
					state.m_fFastenerBreakStretch = anchor.GetFastenerBreakStretch();
					state.m_bPinsOnBody = anchor.PinsOnBody();
					state.m_fPinBreakImpulse = anchor.GetPinBreakImpulse();
					state.m_fPinPlay = anchor.GetPinPlay();
					state.m_fSlideTravel = anchor.GetSlideTravel();
					state.m_fSeatHeight = anchor.GetSeatHeight();
				}
				state.m_vTrack = local[2];
				state.m_vTrack.Normalize();
				state.m_fDamageHazardRemaining = NewDamageHazardBudget();
				IEntity socketEntity = FindCableSocket(child);
				if (socketEntity && !state.IsFastener())
				{
					state.m_Socket = PM_MooringSocketComponent.Cast(socketEntity.FindComponent(PM_MooringSocketComponent));
					state.m_vMouth = state.m_Socket.Configure(owner, child, state.m_fMouthDistance);
				}
				m_aStates.Insert(state);
				m_aPoints.Insert(child);
			}

			child = child.GetSibling();
		}
		while (m_aStates.Count() < MAX_LINES && IsPointDeleted(m_aStates.Count()))
			AddDeletedLine();

		m_bPointsRead = !m_aStates.IsEmpty();
		return m_bPointsRead;
	}

	protected bool IsPointDeleted(int line)
	{
		return (m_iDeletedPoints & (1 << line)) != 0;
	}

	//! Holds a deleted point's line number; it has no point or socket and stays snapped.
	protected void AddDeletedLine()
	{
		PM_MooringLineState state = new PM_MooringLineState();
		state.m_iLineIndex = m_aStates.Count();
		state.m_bSnapped = true;
		m_aStates.Insert(state);
		m_aPoints.Insert(null);
	}

	//! Compose local transforms so a nested slot does not depend on cached child world poses.
	static void TransformInBody(IEntity entity, IEntity body, out vector result[4])
	{
		Math3D.MatrixIdentity4(result);
		while (entity && entity != body)
		{
			vector local[4], composed[4];
			entity.GetLocalTransform(local);
			Math3D.MatrixMultiply4(local, result, composed);
			Math3D.MatrixCopy(composed, result);
			entity = entity.GetParent();
		}
	}

	//! A socket may sit beneath an aiming pivot so the mounting plate can stay upright.
	protected static IEntity FindCableSocket(IEntity parent)
	{
		IEntity child = parent.GetChildren();
		while (child)
		{
			if (child.FindComponent(PM_MooringSocketComponent))
				return child;

			IEntity socket = FindCableSocket(child);
			if (socket)
				return socket;

			child = child.GetSibling();
		}
		return null;
	}

	//! Shared solver/presentation geometry, composed from local transforms to avoid stale slot poses.
	protected static vector LeadAndMouthOfPoint(IEntity point, IEntity body, PM_CableFittingComponent settings, vector pointLocal[4], out vector mouth)
	{
		PM_MooringPointComponent anchor = PM_MooringPointComponent.Cast(settings);
		if (!anchor)
		{
			mouth = pointLocal[3];
			return pointLocal[0];
		}
		vector axis = anchor.GetLead();
		if (axis.LengthSq() < 0.000001)
			axis = Vector(1, 0, 0);

		vector lead = pointLocal[0] * axis[0] + pointLocal[1] * axis[1] + pointLocal[2] * axis[2];
		IEntity socket = FindCableSocket(point);
		vector socketInBody[4];
		if (socket)
		{
			TransformInBody(socket, body, socketInBody);
			if (anchor.UsesSocketLead())
				lead = socketInBody[0];
		}

		if (lead.LengthSq() < 0.000001)
			lead = pointLocal[0];

		if (lead.LengthSq() < 0.000001)
			lead = Vector(1, 0, 0);

		lead.Normalize();
		mouth = pointLocal[3] + lead * anchor.GetMouthDistance();
		if (socket && anchor.GetAnchorMode() != PM_EMooringAnchorMode.FASTENER)
			mouth = Vector(anchor.GetMouthDistance(), 0, 0).Multiply4(socketInBody);
		return lead;
	}

	override void OnDelete(IEntity owner)
	{
		foreach (PM_MooringRope rope : m_aRopes)
		{
			DeleteRope(rope);
		}
		foreach (PM_MooringLineState state : m_aStates)
		{
			DestroyPin(state);
		}
		s_aPinHolders.RemoveItem(this);
		for (int index = s_aPinHolders.Count() - 1; index >= 0; index--)
		{
			PM_MooringComponent holder = s_aPinHolders[index];
			if (holder)
				holder.ReleasePinsOn(owner);
			else
				s_aPinHolders.Remove(index);
		}

		super.OnDelete(owner);
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (timeSlice <= 0)
			return;
		InitializeSettings();

		// Hull destruction also releases fittings with independently managed health,
		// including a body which has already stopped simulating.
		if (m_DamageManager && m_DamageManager.GetState() == EDamageState.DESTROYED)
		{
			if (!m_bPointsRead) CollectPoints(owner);
			SnapForDamage(owner);
			return;
		}

		Physics physics = owner.GetPhysics();
		// Operated anchors tick on child fittings even when their body is collision-only.
		// Impulses still change its stored velocity there, accumulating a kick for its next wake.
		if (!physics || !physics.IsDynamic() || physics.GetSimulationState() != SimulationState.SIMULATION || physics.GetMass() <= 0)
			return;

		if (!m_bMoored)
		{
			if (m_bAnchored)
				return;

			// The prefab's children exist by now even when they did not at init.
			m_bMoored = CollectPoints(owner);
			if (!m_bMoored)
			{
				Print("PM_MooringComponent: " + owner.GetName() + " has no PM_MooringPoint children, so it is not moored", LogLevel.WARNING);
				m_bAnchored = true;
				return;
			}
		}

		m_fSimulatedTime += timeSlice;
		// The world may not answer traces on the first steps, so the body hangs still until its
		// fasteners' surfaces are found. After that it falls and is seated on the step a surface comes
		// within reach, so nothing fastens it where it happens to land or rock.
		if (!m_bPlaced)
		{
			m_bPlaced = PlaceAtFasteners(owner, physics);
			if (!m_bPlaced)
			{
				if (m_fSimulatedTime <= PLACEMENT_TIMEOUT)
				{
					physics.SetVelocity(vector.Zero);
					physics.SetAngularVelocity(vector.Zero);
				}
				else if (!m_bWarnedUnseated)
				{
					m_bWarnedUnseated = true;
					Print(string.Format("PM_MooringComponent: %1 found no surface under any seated fastener within %2 s; it falls until one is within %3 m, then seats", owner.GetName(), PLACEMENT_TIMEOUT, PLACEMENT_REACH), LogLevel.WARNING);
				}
				return;
			}
		}
		if (!m_bAnchored)
		{
			if (m_fSimulatedTime < m_fSettleTime)
				return;

			if (m_fSimulatedTime < m_fNextAnchorAttempt)
				return;
			m_fNextAnchorAttempt = m_fSimulatedTime + 0.5;
			if (!FixAnchors(owner, physics))
				return;
		}
		if (!m_bRopeDataRecorded)
			RecordRopeLines(owner);

		bool traceUnfastened = m_fSimulatedTime >= m_fNextAnchorAttempt;
		if (traceUnfastened)
			m_fNextAnchorAttempt = m_fSimulatedTime + 0.5;
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			if (m_aPoints[index] && !m_aPoints[index].IsDeleted())
				continue;
			state.m_Point = null;
			state.m_Socket = null;
			if (!IsPointDeleted(index))
			{
				m_iDeletedPoints |= 1 << index;
				Replication.BumpMe();
			}
			if (!state.m_bSnapped)
				Snap(owner, index, "mooring point deleted");
		}
		SnapForDamage(owner);
		if (m_bHasFittings && m_fSimulatedTime >= m_fNextSnapDistanceCheck)
		{
			m_fNextSnapDistanceCheck = m_fSimulatedTime + SNAP_DISTANCE_INTERVAL;
			UpdateSnapDistances();
		}

		// The direct transform is centred on the centre of mass, not the model origin.
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector centerOfMass = physics.GetCenterOfMass();
		vector bodyWorld[4];
		Math3D.MatrixCopy(transform, bodyWorld);
		bodyWorld[3] = PointInWorld(transform, -centerOfMass);
		float mass = physics.GetMass();
		vector velocityBeforeLines = physics.GetVelocity();
		vector submittedImpulse = vector.Zero;
		m_iSwivelTick++;
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			// Snap hung the fitting in its fixed broken-line pose once.
			if (state.m_bSnapped)
				continue;

			if (state.m_eAnchorMode == PM_EMooringAnchorMode.MANUAL && (!state.m_AnchorMarker || state.m_AnchorMarker.IsDeleted()))
			{
				Snap(owner, index, "manual anchor deleted");
				continue;
			}

			if (state.m_bUnfastened)
			{
				if (ConsumeDamagedMountHazard(owner, index, state, 0))
					continue;
				if (traceUnfastened)
					TraceUnfastened(owner, transform, index, state);
				continue;
			}

			Physics anchorPhysics;
			if (state.m_bDynamicAnchor)
			{
				if (!state.m_AnchorBody || state.m_AnchorBody.IsDeleted())
				{
					Snap(owner, index, "anchor body deleted");
					continue;
				}

				state.m_vAnchor = PM_GuidedPull.ModelPointInWorld(state.m_AnchorBody, state.m_vAnchorInBody);
				anchorPhysics = state.m_AnchorBody.GetPhysics();
				if (anchorPhysics && (!anchorPhysics.IsDynamic() || anchorPhysics.GetSimulationState() != SimulationState.SIMULATION || anchorPhysics.GetMass() <= 0))
					anchorPhysics = null;
			}
			float restLength = state.m_fRestLength;
			if (state.m_bResetting)
				restLength = WinchLength(index, state, timeSlice);
			if (state.m_Socket && (m_iSwivelTick + index) % SWIVEL_INTERVAL == 0)
				state.m_vMouth = state.m_Socket.UpdateForAnchor(bodyWorld, state.m_vAnchor, restLength, m_bShowsVisuals);
			float forceRestLength = GetCableForceRestLength(state, restLength);

			vector mouth = PointInWorld(transform, state.m_vMouth - centerOfMass);
			vector forcePoint = GetCableForcePoint(physics, state, mouth);
			if (state.m_bPinsOnBody && !state.m_Pin && !state.m_bResetting && (anchorPhysics || !state.m_bDynamicAnchor))
				CreatePin(owner, physics, anchorPhysics, index, state, mouth);
			vector toAnchor = GetCableForceSpan(state, state.m_vAnchor - mouth);
			// A line that slides sees only the offset beyond its travel along its track.
			if (state.IsFastener() && !state.m_Pin && state.m_fSlideTravel > 0)
			{
				vector track = transform[0] * state.m_vTrack[0] + transform[1] * state.m_vTrack[1] + transform[2] * state.m_vTrack[2];
				float along = vector.Dot(toAnchor, track);
				toAnchor = toAnchor - track * Math.Clamp(along, -state.m_fSlideTravel, state.m_fSlideTravel);
			}
			float distance = toAnchor.Length();
			state.m_fStretch = distance - forceRestLength;
			state.m_fTension = 0;
			// A winching line is held at its destroyed point's zero health until it is in. Its stretch is
			// measured from the winch length, so it breaks only if it lags the winch by more than the
			// stretch that breaks it, and an overload still breaks it rather than its neighbours.
			if (!state.m_bResetting && ConsumeDamagedMountHazard(owner, index, state, 0))
				continue;
			if (IsLineTemporarilySlack(state))
			{
				state.m_vDragVelocity = vector.Zero;
				continue;
			}
			float breakExtension = CableBreakExtension(state);
			bool breaksByStretch = m_fBreakStrain > 0;
			if (state.IsFastener())
			{
				breakExtension = state.m_fFastenerBreakStretch;
				breaksByStretch = breakExtension > 0;
			}
			bool strainExceeded = breaksByStretch && state.m_fStretch > breakExtension;
			if (strainExceeded && (state.IsFastener() || state.m_Pin))
			{
				Snap(owner, index, string.Format("stretched %1 m, strain %2 percent", state.m_fStretch, 100 * state.m_fStretch / state.m_fRestLength));
				continue;
			}

			// A pinned line is held by its joint; the spring only pulls it while it winches in.
			if (state.m_fStretch <= 0 || distance < 0.001 || state.m_Pin)
			{
				state.m_vDragVelocity = vector.Zero;
				continue;
			}

			vector direction = toAnchor / distance;
			// Both ends move when the anchor rides on a body: the spring sees their relative speed.
			vector anchorVelocity;
			if (anchorPhysics)
				anchorVelocity = anchorPhysics.GetVelocityAt(state.m_vAnchor);
			else
				anchorVelocity = state.m_vDragVelocity;
			float stretchingSpeed = vector.Dot(anchorVelocity - physics.GetVelocityAt(forcePoint), direction);

			// Rotation only adds to the inverse mass at a fitting, so the bodies' point masses are
			// its floor and the estimate before this line has pulled.
			float pointInverseMass = 1 / mass;
			if (anchorPhysics)
				pointInverseMass += 1 / anchorPhysics.GetMass();
			if (state.m_fInverseMassAlongLine < pointInverseMass)
				state.m_fInverseMassAlongLine = pointInverseMass;

			float loadedExtension, loadStep;
			float denominator = SolveCableLoad(state, stretchingSpeed, timeSlice, breaksByStretch, breakExtension, loadedExtension, loadStep);
			if (strainExceeded)
			{
				// Transfer a final pull at the fracture extension, never the overstretched spring load.
				float fractureTension = Math.Min(state.m_fTension, Math.Max(0, m_fStiffness * breakExtension));
				submittedImpulse += ApplyBreakingCableImpulse(physics, anchorPhysics, state, forcePoint, direction, fractureTension, timeSlice);
				Snap(owner, index, string.Format("stretched %1 m, strain %2 percent", state.m_fStretch, 100 * state.m_fStretch / state.m_fRestLength));
				continue;
			}
			if (!state.IsFastener() && m_fBreakTension > 0 && state.m_fTension > m_fBreakTension)
			{
				submittedImpulse += ApplyBreakingCableImpulse(physics, anchorPhysics, state, forcePoint, direction, state.m_fTension, timeSlice);
				Snap(owner, index, string.Format("tension %1 N exceeds %2 N", state.m_fTension, m_fBreakTension));
				continue;
			}
			vector dragVelocity, dragMovement;
			SolveGroundAnchorDrag(state, direction, stretchingSpeed, denominator, loadedExtension, loadStep, timeSlice, dragVelocity, dragMovement);
			// Slowing or re-sticking an already moving anchor can increase its cable load.
			// Both the catch trial and the final coupled force must respect snap strength.
			if (!state.IsFastener() && m_fBreakTension > 0 && state.m_fTension > m_fBreakTension)
			{
				submittedImpulse += ApplyBreakingCableImpulse(physics, anchorPhysics, state, forcePoint, direction, state.m_fTension, timeSlice);
				Snap(owner, index, string.Format("drag tension %1 N exceeds %2 N", state.m_fTension, m_fBreakTension));
				continue;
			}
			if (!state.m_bResetting && ConsumeDamagedMountHazard(owner, index, state, timeSlice))
				continue;
			// Commit motion only once all breaking checks accept the coupled load.
			state.m_vDragVelocity = dragVelocity;
			state.m_vAnchor += dragMovement;
			if (dragMovement.LengthSq() > 0)
			{
				toAnchor = GetCableForceSpan(state, state.m_vAnchor - mouth);
				distance = toAnchor.Length();
				state.m_fStretch = distance - forceRestLength;
				if (distance >= 0.001)
					direction = toAnchor / distance;
			}
			if (!anchorPhysics)
			{
				anchorVelocity = state.m_vDragVelocity;
				stretchingSpeed = vector.Dot(anchorVelocity - physics.GetVelocityAt(forcePoint), direction);
			}
			float lineImpulse = state.m_fTension * timeSlice;
			vector impulse = direction * lineImpulse;
			physics.ApplyImpulseAt(forcePoint, impulse);
			if (lineImpulse > 0)
				state.m_bHasPulled = true;
			submittedImpulse += impulse;
			if (anchorPhysics)
			{
				anchorPhysics.ApplyImpulseAt(state.m_vAnchor, -impulse);
				anchorVelocity = anchorPhysics.GetVelocityAt(state.m_vAnchor);
			}

			// The engine applies an impulse to velocity at once, rotation included, so the change in
			// stretching speed this pull caused is its inverse mass. Changes too small to read cleanly
			// in single precision keep the previous value.
			float speedChange = stretchingSpeed - vector.Dot(anchorVelocity - physics.GetVelocityAt(forcePoint), direction);
			if (speedChange > 0.0001)
				state.m_fInverseMassAlongLine = Math.Max(pointInverseMass, speedChange / lineImpulse);
		}
		PublishGroundAnchorPositions();

		if (m_bLogLines)
			LogLines(owner, timeSlice, mass, velocityBeforeLines, physics.GetVelocity(), submittedImpulse);

		// Resettable fittings must keep accepting repairs after all lines break.
		if (CountIntactLines() == 0 && !m_bHasFittings)
			ClearEventMask(GetOwner(), GetSimulationEventMask());
	}

	//! A mechanical cable break transfers one final, strength-limited pull before releasing.
	//! This bounds the fracture response to one simulation step without moving a ground anchor.
	protected vector ApplyBreakingCableImpulse(Physics physics, Physics anchorPhysics, PM_MooringLineState state, vector forcePoint, vector direction, float tension, float timeSlice)
	{
		if (state.IsFastener() || state.m_Pin)
			return vector.Zero;
		tension = Math.Max(0, tension);
		if (m_fBreakTension > 0)
			tension = Math.Min(tension, m_fBreakTension);
		if (tension <= 0)
			return vector.Zero;
		vector impulse = direction * (tension * timeSlice);
		physics.ApplyImpulseAt(forcePoint, impulse);
		if (anchorPhysics)
			anchorPhysics.ApplyImpulseAt(state.m_vAnchor, -impulse);
		return impulse;
	}

	//! The length a resetting line's spring pulls to: from the span it reconnected at down to its
	//! rest length over its point's pull time, on a smooth ramp. Ends the reset once the line is in.
	protected float WinchLength(int index, PM_MooringLineState state, float timeSlice)
	{
		state.m_fResetElapsed += timeSlice;
		float ramp = Math.Clamp(state.m_fResetElapsed / state.m_Point.GetPullTime(), 0, 1);
		if (ramp >= 1)
		{
			Print(string.Format("PM_MooringComponent: %1 %2 %3 winched in to its rest length %4 m, span %5 m", GetOwner().GetName(), state.GetKindName(), index, state.m_fRestLength, state.m_fRestLength + state.m_fStretch), LogLevel.NORMAL);
			EndReset(state, true);
			return state.m_fRestLength;
		}

		float paidOut = PM_GuidedPull.RampGapLeft(ramp);
		return state.m_fRestLength + (state.m_fWinchFromLength - state.m_fRestLength) * paidOut;
	}

	//! Traces an unfastened fastener from its live mouth down its lead again. One that meets something
	//! is fastened there as it would have been at anchoring.
	protected void TraceUnfastened(IEntity owner, vector transform[4], int index, PM_MooringLineState state)
	{
		vector lead = transform[0] * state.m_vLead[0] + transform[1] * state.m_vLead[1] + transform[2] * state.m_vLead[2];
		lead.Normalize();
		vector mouth = PM_GuidedPull.ModelPointInWorld(owner, state.m_vMouth);
		if (!AnchorOnBody(owner, state, index, mouth, lead))
			return;

		SetUnfastened(state, false);
		state.m_vSeat = mouth;
		if (state.m_AnchorBody)
			state.m_vSeat = state.m_AnchorBody.CoordToLocal(mouth);
		state.m_bDynamicAnchor = state.m_AnchorBody != null;
		state.m_fRestLength = GetAssignedCableLength(state, mouth, state.m_vAnchor);
	}

	protected void SetUnfastened(PM_MooringLineState state, bool unfastened)
	{
		state.m_bUnfastened = unfastened;
		PM_MooringPointComponent anchor = PM_MooringPointComponent.Cast(state.m_Point);
		if (anchor)
			anchor.SetUnfastened(unfastened);
	}

	//! Pins a fastener to what it met: a joint at its mouth that holds the mouth there within the
	//! pin's play on every axis and leaves every rotation free, so the body turns about it. On a
	//! moving body the joint is between the two bodies, its frames relative to each body's centre of
	//! mass, and while any pin between them holds they do not collide with each other, so the pins
	//! are their only contact and nothing resting on the other body can push it; once the last pin
	//! goes they collide again. On terrain or a static body the joint is to the world at the mouth.
	protected void CreatePin(IEntity owner, Physics physics, Physics anchorPhysics, int index, PM_MooringLineState state, vector mouth)
	{
		state.m_vPinWorld = mouth;
		if (TryPairGroundPins(owner, physics, index, state))
			return;
		vector sourceDirect[4], mouthWorld[4], sourceFrame[4], targetFrame[4];
		physics.GetDirectWorldTransform(sourceDirect);
		Math3D.MatrixIdentity4(mouthWorld);
		mouthWorld[3] = mouth;
		Math3D.MatrixInvMultiply4(sourceDirect, mouthWorld, sourceFrame);
		Physics6DOFJoint pin;
		string target = "the world";
		if (anchorPhysics)
		{
			target = state.m_AnchorBody.GetName();
			vector targetDirect[4];
			anchorPhysics.GetDirectWorldTransform(targetDirect);
			Math3D.MatrixInvMultiply4(targetDirect, mouthWorld, targetFrame);
			pin = PhysicsJoint.Create6DOF(owner, state.m_AnchorBody, sourceFrame, targetFrame, true, state.m_fPinBreakImpulse);
		}
		else
			pin = PhysicsJoint.Create6DOF(owner, null, sourceFrame, mouthWorld, false, state.m_fPinBreakImpulse);
		if (!pin)
		{
			Print(string.Format("PM_MooringComponent: %1 fastener %2 could not pin to %3; it holds by its line", owner.GetName(), index, target), LogLevel.WARNING);
			state.m_bPinsOnBody = false;
			return;
		}

		// A lower limit above its upper limit frees that axis.
		float play = Math.Max(0, state.m_fPinPlay);
		pin.SetLinearLimits(Vector(-play, -play, -play), Vector(play, play, play));
		pin.SetAngularLimits("1 1 1", "-1 -1 -1");
		state.m_Pin = pin;
		if (anchorPhysics && !s_aPinHolders.Contains(this))
			s_aPinHolders.Insert(this);
		if (!anchorPhysics && IsFixedGroundPin(state))
			SetEventMask(owner, EntityEvent.POSTSIMULATE);
		Print(string.Format("PM_MooringComponent: %1 fastener %2 pinned to %3 at %4 with %5 m of play", owner.GetName(), index, target, mouth, play), LogLevel.NORMAL);
	}

	//! A fastener pinned to the ground or a static body with no play, which only damage or stretch breaks.
	protected bool IsFixedGroundPin(PM_MooringLineState state)
	{
		return state.IsFastener() && !state.m_bDynamicAnchor && state.m_fPinPlay <= 0 && state.m_fPinBreakImpulse < 0;
	}

	//! Two fixed points allow only rotation about their connecting axis. Solve that as one hinge,
	//! so heavy moving attachments cannot make two independent point joints alternately yield.
	protected bool TryPairGroundPins(IEntity owner, Physics physics, int index, PM_MooringLineState state)
	{
		if (!IsFixedGroundPin(state))
			return false;
		foreach (int otherIndex, PM_MooringLineState other : m_aStates)
		{
			if (otherIndex == index || !other.m_Pin || other.m_iPinMate >= 0 || !IsFixedGroundPin(other) || other.m_bSnapped || other.m_bResetting || other.m_bUnfastened)
				continue;
			vector localAxis = state.m_vMouth - other.m_vMouth;
			vector worldAxis = state.m_vPinWorld - other.m_vPinWorld;
			if (localAxis.LengthSq() < 0.0001 || worldAxis.LengthSq() < 0.0001)
				continue;
			localAxis.Normalize();
			worldAxis.Normalize();
			PhysicsHingeJoint hinge = PhysicsJoint.CreateHinge(owner, null, other.m_vMouth - physics.GetCenterOfMass(), localAxis, other.m_vPinWorld, worldAxis, false);
			if (!hinge)
				return false;
			DestroyPin(other);
			state.m_Pin = hinge;
			other.m_Pin = hinge;
			state.m_iPinMate = otherIndex;
			other.m_iPinMate = index;
			SetEventMask(owner, EntityEvent.POSTSIMULATE);
			Print(string.Format("PM_MooringComponent: %1 fixed fasteners %2 and %3 share a ground hinge", owner.GetName(), otherIndex, index), LogLevel.NORMAL);
			return true;
		}
		return false;
	}

	//! Project native solver drift back onto the fixed ground pins after physics, as CBM does for ground
	//! support. A shared hinge keeps rotation and velocity about its axis and a lone pin keeps all of them;
	//! neither lets its ground points travel.
	override void EOnPostSimulate(IEntity owner, float timeSlice)
	{
		Physics physics = owner.GetPhysics();
		if (Replication.IsClient() || !physics || !physics.IsDynamic())
			return;
		PM_MooringLineState held;
		foreach (PM_MooringLineState state : m_aStates)
		{
			if (!state.m_Pin || !IsFixedGroundPin(state))
				continue;
			held = state;
			if (state.m_iPinMate >= 0)
				break;
		}
		if (!held)
		{
			ClearEventMask(owner, EntityEvent.POSTSIMULATE);
			return;
		}

		vector pose[4];
		physics.GetDirectWorldTransform(pose);
		vector angular = physics.GetAngularVelocity();
		vector centre = physics.GetCenterOfMass();
		if (held.m_iPinMate >= 0)
		{
			PM_MooringLineState mate = m_aStates[held.m_iPinMate];
			vector localAxis = mate.m_vMouth - held.m_vMouth;
			vector worldAxis = mate.m_vPinWorld - held.m_vPinWorld;
			localAxis.Normalize();
			worldAxis.Normalize();
			vector axis = localAxis.Multiply3(pose);
			vector correctionAxis = SCR_Math3D.Cross(axis, worldAxis);
			float sine = correctionAxis.Length();
			if (sine > 0.000001)
			{
				vector corrected[4];
				SCR_Math3D.RotateAround(pose, pose[3], correctionAxis / sine, Math.Atan2(sine, vector.Dot(axis, worldAxis)), corrected);
				Math3D.MatrixCopy(corrected, pose);
			}
			angular = worldAxis * vector.Dot(angular, worldAxis);
		}
		pose[3] = held.m_vPinWorld - (held.m_vMouth - centre).Multiply3(pose);
		vector velocity = SCR_Math3D.Cross(angular, pose[3] - held.m_vPinWorld);
		vector entity[4];
		owner.GetWorldTransform(entity);
		for (int basis = 0; basis < 3; basis++)
			pose[basis] = pose[basis] * entity[basis].Length();
		pose[3] = pose[3] - centre.Multiply3(pose);
		owner.SetWorldTransform(pose);
		owner.Update();
		physics.SetVelocity(velocity);
		physics.SetAngularVelocity(angular);
	}

	//! A shared ground hinge is removed once. Its surviving fastener creates an independent point
	//! joint on the next simulation step, retaining the freedom of a single remaining bolt.
	//! Destroys a pin's joint while both of its bodies still exist. Deleting a body does not
	//! reliably remove its joints, so this also runs from OnDelete, where the owner already counts
	//! as deleted but keeps its physics until the engine destroys it.
	protected void DestroyPin(PM_MooringLineState state)
	{
		PhysicsJoint pin = state.m_Pin;
		state.m_Pin = null;
		if (state.m_iPinMate >= 0)
		{
			PM_MooringLineState mate = m_aStates[state.m_iPinMate];
			mate.m_Pin = null;
			mate.m_iPinMate = -1;
			state.m_iPinMate = -1;
		}
		if (pin && PinAnchorExists(state))
			pin.Destroy();
	}

	//! The engine nulls references to a destroyed body; one only marked deleted keeps its physics.
	protected bool PinAnchorExists(PM_MooringLineState state)
	{
		return !state.m_bDynamicAnchor || (state.m_AnchorBody && state.m_AnchorBody.GetPhysics());
	}

	//! Releases this mooring's pins anchored on a body that is being deleted, while it still exists.
	void ReleasePinsOn(IEntity body)
	{
		foreach (PM_MooringLineState state : m_aStates)
		{
			if (!state.m_Pin || !state.m_bDynamicAnchor)
				continue;
			IEntity anchor = state.m_AnchorBody;
			while (anchor && anchor != body)
			{
				anchor = anchor.GetParent();
			}
			if (anchor)
				DestroyPin(state);
		}
	}

	protected void ReattachLine(IEntity owner, int index)
	{
		PM_MooringLineState state = m_aStates[index];
		state.m_bSnapped = false;
		state.m_bHasPulled = false;
		state.m_bSocketReleased = false;
		state.m_fTension = 0;
		state.m_fDamageHazardRemaining = NewDamageHazardBudget();
		m_iSnappedLines = m_iSnappedLines & ~(1 << index);
		Replication.BumpMe();
		SetEventMask(GetOwner(), GetSimulationEventMask());
		ResumeVisuals(owner);
	}

	protected void EndReset(PM_MooringLineState state, bool seated)
	{
		state.m_bResetting = false;
		state.m_bHasPulled = false;
		m_fNextSnapDistanceCheck = 0;
		if (state.m_Point)
			state.m_Point.FinishReset(seated);
	}

	//! A machine that draws moorings stops its frame updates once every line has snapped and its
	//! visuals have finished, so a reset line starts them again.
	protected void ResumeVisuals(IEntity owner)
	{
		if (Replication.IsClient() || !System.IsConsoleApp())
			SetEventMask(GetOwner(), EntityEvent.FRAME);
	}

	void OnSnappedLinesChanged()
	{
		ResumeVisuals(GetOwner());
	}

	//! The anchor in the world now, or false once the body it rides on has gone.
	protected bool AnchorInWorld(PM_MooringLineState state, out vector anchor)
	{
		anchor = state.m_vAnchor;
		if (!state.m_bDynamicAnchor)
			return true;
		if (!state.m_AnchorBody || state.m_AnchorBody.IsDeleted())
			return false;
		anchor = PM_GuidedPull.ModelPointInWorld(state.m_AnchorBody, state.m_vAnchorInBody);
		return true;
	}

	//! A cable can be reset while its mouth is within its rest length, the stretch that breaks it and
	//! its point's snap distance of the anchor. A fastener can be reset while its mouth is within the
	//! snap distance of its seat.
	protected bool IsWithinSnapDistance(PM_MooringLineState state)
	{
		if (state.m_bUnfastened)
			return true;
		vector anchor;
		if (!state.m_Point || !AnchorInWorld(state, anchor))
			return false;
		if (state.m_eAnchorMode == PM_EMooringAnchorMode.MANUAL && (!state.m_AnchorMarker || state.m_AnchorMarker.IsDeleted()))
			return false;

		IEntity body = GetMooringBody();
		if (!body || body.IsDeleted())
			return false;
		vector mouth = PM_GuidedPull.ModelPointInWorld(body, state.m_vMouth);
		float snapDistance = state.m_Point.GetSnapDistance();
		if (!state.IsFastener())
			return vector.Distance(mouth, anchor) <= state.m_fRestLength + CableBreakExtension(state) + snapDistance;

		vector seat = state.m_vSeat;
		if (state.m_bDynamicAnchor)
			seat = PM_GuidedPull.ModelPointInWorld(state.m_AnchorBody, state.m_vSeat);
		return vector.Distance(mouth, seat) <= snapDistance;
	}

	protected void UpdateSnapDistances()
	{
		foreach (PM_MooringLineState state : m_aStates)
		{
			if (state.m_bSnapped && !state.m_bResetting && state.m_Point && state.m_Point.HasHealth())
				state.m_Point.SetWithinSnapDistance(IsWithinSnapDistance(state));
		}
	}

	//! Server: starts the reset of a destroyed point's line. The line reconnects at once at its present
	//! span and winches in to its rest length over the point's pull time, pulling the body back to
	//! where its lines held it. Several fasteners reset together pull the body to the pose that
	//! satisfies them all, as they held it before. The point's health returns when the line is in.
	//! Returns false when the line cannot be reset now.
	bool ResetLine(IEntity pointEntity)
	{
		if (Replication.IsClient() || !m_bAnchored)
			return false;
		int index = FindLineIndexForPoint(pointEntity);
		if (index < 0 || index >= m_aStates.Count())
			return false;
		PM_MooringLineState state = m_aStates[index];
		if (!state.m_bSnapped || state.m_bResetting || !IsWithinSnapDistance(state))
			return false;

		IEntity owner = GetMooringBody();
		if (!owner || owner.IsDeleted())
			return false;
		// An unfastened line has nothing to winch to; it goes on tracing for something to meet.
		if (state.m_bUnfastened)
		{
			ReattachLine(owner, index);
			EndReset(state, true);
			Print(string.Format("PM_MooringComponent: %1 fastener %2 reset while unfastened", owner.GetName(), index), LogLevel.NORMAL);
			return true;
		}
		state.m_bResetting = true;
		state.m_fResetElapsed = 0;
		vector anchor;
		AnchorInWorld(state, anchor);
		float span = vector.Distance(anchor, PM_GuidedPull.ModelPointInWorld(owner, state.m_vMouth));
		state.m_fWinchFromLength = Math.Max(state.m_fRestLength, span);
		// A fastener still within its rest length is seated already. It pins on the next step rather than
		// leaving its body free to drift past the stretch that breaks it while the winch runs.
		if (state.IsFastener() && span <= state.m_fRestLength)
			state.m_fResetElapsed = state.m_Point.GetPullTime();
		ReattachLine(owner, index);
		Print(string.Format("PM_MooringComponent: %1 %2 %3 reset: winching in from %4 m to %5 m", owner.GetName(), state.GetKindName(), index, state.m_fWinchFromLength, state.m_fRestLength), LogLevel.NORMAL);
		return true;
	}

	protected bool HasMountHealth(int index)
	{
		if (index < 0 || index >= m_aPoints.Count() || index >= m_aStates.Count())
			return false;
		IEntity entity = m_aPoints[index];
		if (!entity || entity.IsDeleted())
			return false;
		PM_CableFittingComponent point = m_aStates[index].m_Point;
		return point && point.HasHealth();
	}

	//! Tension and time, rather than frame count, determine a damaged fixture's
	//! failure odds. A destroyed fixture releases its cable even while slack.
	protected bool ConsumeDamagedMountHazard(IEntity owner, int index, PM_MooringLineState state, float timeSlice)
	{
		if (!HasMountHealth(index))
			return false;
		return ConsumeFittingHazard(owner, index, state, state.m_Point, timeSlice);
	}

	//! Both ends of an operated mooring consume the same line's failure budget.
	protected bool ConsumeFittingHazard(IEntity owner, int index, PM_MooringLineState state, PM_CableFittingComponent point, float timeSlice)
	{
		if (!point || !point.HasHealth())
			return false;
		float health = Math.Clamp(point.GetHealth01(), 0, 1);
		if (health <= 0 || point.IsDestroyed())
		{
			Snap(owner, index, "mount destroyed");
			return true;
		}
		if (state.m_fTension <= 0 || health >= 1 || m_fDamagedMountSnapRate <= 0)
			return false;

		float loss = 1 - health;
		float load = Math.Clamp(state.m_fTension / Math.Max(1, m_fDamageReferenceTension), 0, 4);
		state.m_fDamageHazardRemaining -= m_fDamagedMountSnapRate * loss * loss * load * timeSlice;
		if (state.m_fDamageHazardRemaining > 0)
			return false;

		Snap(owner, index, string.Format("damaged mount, health %1, tension %2 N", health, state.m_fTension));
		return true;
	}

	protected vector PointInWorld(vector transform[4], vector fromCenterOfMass)
	{
		return transform[3] + transform[0] * fromCenterOfMass[0] + transform[1] * fromCenterOfMass[1] + transform[2] * fromCenterOfMass[2];
	}

	//! Permanent moorings retain their authored/entity pose; operated anchors can
	//! capture the same current physics pose that their first cable solve will use.
	protected void CaptureReferenceTransform(IEntity owner, vector transform[4])
	{
		owner.GetWorldTransform(transform);
	}

	//! Ocean waves must not set cable length. Inland water and banks can slope,
	//! so they retain the settled body pose instead of an artificial level datum.
	protected void CaptureWaterReference(IEntity owner, bool placeBody = true)
	{
		if (!m_bUseWaterLevelReference || m_bHasWaterReference)
			return;

		vector initial[4];
		if (placeBody && m_bHasInitialTransform)
			Math3D.MatrixCopy(m_InitialTransform, initial);
		else
			CaptureReferenceTransform(owner, initial);
		float waterLevel;
		EWaterSurfaceType surfaceType;
		if (!QueryReferenceWaterLevel(owner.GetWorld(), initial[3], waterLevel, surfaceType))
		{
			Print(string.Format("PM_MooringComponent: %1 has no water reference; using its settled pose", owner.GetName()), LogLevel.WARNING);
			return;
		}
		if (surfaceType != EWaterSurfaceType.WST_OCEAN)
			return;

		Math3D.AnglesToMatrix(Vector(Math3D.MatrixToAngles(initial)[0], 0, 0), m_WaterReference);
		m_WaterReference[3] = Vector(initial[3][0], waterLevel + m_fReferenceHeightAboveWater, initial[3][2]);
		m_bHasWaterReference = true;
		Print(string.Format("PM_MooringComponent: %1 water reference=%2 neutralOrigin=%3 slack=%4 m", owner.GetName(), waterLevel, m_WaterReference[3], m_fSlack), LogLevel.NORMAL);
		if (!placeBody)
			return;

		// The body starts in its reference pose, level at its floating height, however it was placed:
		// a body placed low is launched by the water and shoves whatever rests on it.
		Physics physics = owner.GetPhysics();
		if (physics)
		{
			physics.SetVelocity(vector.Zero);
			physics.SetAngularVelocity(vector.Zero);
		}
		owner.SetTransform(m_WaterReference);
		// Commits the move to the hierarchy and physics now, so children and traces see it.
		owner.Update();
		if (physics)
		{
			physics.SetVelocity(vector.Zero);
			physics.SetAngularVelocity(vector.Zero);
		}
		if (vector.DistanceSq(initial[3], m_WaterReference[3]) > 0.0001)
			Print(string.Format("PM_MooringComponent: %1 moved from its placed %2 to its floating pose", owner.GetName(), initial[3]), LogLevel.NORMAL);
	}

	protected bool QueryReferenceWaterLevel(BaseWorld world, vector position, out float height, out EWaterSurfaceType surfaceType)
	{
		vector surface;
		vector waterTransform[4];
		vector extents;
		float terrainY = world.GetSurfaceY(position[0], position[2]);
		// A raised river can overlap lower water. Find the first surface below the placed dock.
		for (float probeY = Math.Max(position[1], terrainY); probeY >= terrainY; probeY = Math.Max(terrainY, probeY - 0.5))
		{
			vector probe = Vector(position[0], probeY, position[2]);
			if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, surfaceType, waterTransform, extents))
			{
				height = surface[1];
				if (surfaceType == EWaterSurfaceType.WST_OCEAN)
					height = world.GetOceanBaseHeight();
				if (height > terrainY)
					return true;
			}
			if (probeY == terrainY)
				break;
		}
		return false;
	}

	protected Resource LoadPrefab(IEntity owner, ResourceName prefab, string role)
	{
		if (prefab.IsEmpty())
			return null;

		Resource resource = Resource.Load(prefab);
		if (resource && resource.IsValid())
			return resource;

		Print(string.Format("PM_MooringComponent: %1 cannot load the %2 prefab %3", owner.GetName(), role, prefab), LogLevel.WARNING);
		return null;
	}

	protected IEntity ResolveManualAnchor(IEntity owner, PM_MooringLineState state)
	{
		return owner.GetWorld().FindEntityByName(state.m_sAnchorName);
	}

	//! Fixes cables from the level ocean reference when enabled, otherwise from the
	//! full settled pose. Fasteners always trace from the actual pose.
	protected bool FixAnchors(IEntity owner, Physics physics)
	{
		// Missing manual markers are an authoring error, not permission to invent
		// an endpoint. Retry while entities stream in; freeze no partial setup.
		foreach (PM_MooringLineState manual : m_aStates)
		{
			if (manual.m_eAnchorMode != PM_EMooringAnchorMode.MANUAL)
				continue;
			IEntity marker = ResolveManualAnchor(owner, manual);
			PM_MooringAnchorComponent anchorMarker;
			if (marker)
				anchorMarker = PM_MooringAnchorComponent.Cast(marker.FindComponent(PM_MooringAnchorComponent));
			if (!anchorMarker || anchorMarker.GetAnchorBody() == owner)
			{
				if (!m_bWarnedManualAnchor)
					Print(string.Format("PM_MooringComponent: %1 cannot bind manual anchor '%2': use a named PM_MooringAnchor on another body or in the world", owner.GetName(), manual.m_sAnchorName), LogLevel.WARNING);
				m_bWarnedManualAnchor = true;
				return false;
			}
			manual.m_AnchorMarker = marker;
		}

		vector transform[4];
		owner.GetWorldTransform(transform);
		vector referenceWorld[4];
		CaptureReferenceTransform(owner, referenceWorld);
		if (m_bHasWaterReference)
			Math3D.MatrixCopy(m_WaterReference, referenceWorld);
		vector settledWorld[4];
		if (!m_bHasWaterReference)
		{
			physics.GetDirectWorldTransform(settledWorld);
			settledWorld[3] = PointInWorld(settledWorld, -physics.GetCenterOfMass());
		}

		int onBodies;
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			vector mouth = PM_GuidedPull.ModelPointInWorld(owner, state.m_vMouth);
			if (state.IsFastener())
			{
				vector leadInWorld = transform[0] * state.m_vLead[0] + transform[1] * state.m_vLead[1] + transform[2] * state.m_vLead[2];
				leadInWorld.Normalize();
				SetUnfastened(state, !AnchorOnBody(owner, state, index, mouth, leadInWorld));
				state.m_vSeat = mouth;
				if (state.m_AnchorBody)
					state.m_vSeat = state.m_AnchorBody.CoordToLocal(mouth);
			}
			else
			{
				if (state.m_eAnchorMode == PM_EMooringAnchorMode.MANUAL)
				{
					PM_MooringAnchorComponent markerComponent = PM_MooringAnchorComponent.Cast(state.m_AnchorMarker.FindComponent(PM_MooringAnchorComponent));
					state.m_AnchorBody = markerComponent.GetAnchorBody();
					state.m_vAnchor = state.m_AnchorMarker.GetOrigin();
					if (state.m_AnchorBody)
					{
						state.m_vAnchorInBody = markerComponent.GetPositionInBody(state.m_AnchorBody);
						state.m_vAnchor = PM_GuidedPull.ModelPointInWorld(state.m_AnchorBody, state.m_vAnchorInBody);
						if (!state.m_AnchorBody.FindComponent(RplComponent))
							Print(string.Format("PM_MooringComponent: %1 line %2 moving anchor body '%3' has no RplComponent; remote clients cannot draw this cable", owner.GetName(), index, state.m_AnchorBody.GetName()), LogLevel.WARNING);
					}
					Print(string.Format("PM_MooringComponent: %1 line %2 manual anchor=%3 at %4", owner.GetName(), index, state.m_sAnchorName, state.m_vAnchor), LogLevel.NORMAL);
				}
				else
				{
					vector direction = GetAutomaticAnchorDirection(state, referenceWorld);
					float reach = Math.Max(0.01, state.m_fAnchorDistance);
					vector provisional = PointInWorld(referenceWorld, state.m_vEye) + direction * reach;
					vector startInBody = state.m_vMouth;
					// Reference solves are not live poses, so the fittings stay put.
					if (state.m_Socket)
						startInBody = state.m_Socket.UpdateForAnchor(referenceWorld, provisional, 0, false);
					vector start = PointInWorld(referenceWorld, startInBody);
					state.m_vAnchor = TraceTerrainAnchor(owner, start, direction, reach, index);
				}

				// All cable modes keep one assigned length. Articulation and later
				// motion only consume slack or stretch it; they never pay out cable.
				vector referenceMouth = state.m_vMouth;
				if (state.m_Socket)
					referenceMouth = state.m_Socket.UpdateForAnchor(referenceWorld, state.m_vAnchor, 0, false);
				mouth = PointInWorld(referenceWorld, referenceMouth);
			}
			state.m_bDynamicAnchor = state.m_AnchorBody != null;
			if (state.m_bDynamicAnchor)
				onBodies++;
			state.m_fRestLength = GetAssignedCableLength(state, mouth, state.m_vAnchor);
			// Inland sockets need the settled pose before the first strain check; later solves are staggered.
			if (state.m_Socket && !m_bHasWaterReference)
				state.m_vMouth = state.m_Socket.UpdateForAnchor(settledWorld, state.m_vAnchor, state.m_fRestLength, m_bShowsVisuals);
			state.m_bHasPulled = false;
		}
		m_bAnchored = true;
		Print(string.Format("PM_MooringComponent: %1 anchored %2 lines at %3, %4 on bodies", owner.GetName(), m_aStates.Count(), owner.GetOrigin(), onBodies), LogLevel.NORMAL);
		return true;
	}

	//! Terrain only: ocean surfaces and passing boats are not ground. A miss
	//! retains the maximum-distance point exactly, as authored.
	protected vector TraceTerrainAnchor(IEntity owner, vector start, vector direction, float reach, int index)
	{
		TraceParam param = new TraceParam();
		param.Start = start;
		param.End = start + direction * reach;
		param.Flags = TraceFlags.WORLD;
		param.Exclude = owner;
		param.LayerMask = EPhysicsLayerPresets.Projectile;
		float fraction = owner.GetWorld().TraceMove(param, null);
		vector anchor = param.Start + (param.End - param.Start) * fraction;
		Print(string.Format("PM_MooringComponent: %1 line %2 auto terrainHit=%3 reach=%4 actual=%5 anchor=%6", owner.GetName(), index, fraction < 1, reach, reach * fraction, anchor), LogLevel.NORMAL);
		return anchor;
	}

	//! Fastener trace: moving body or fixed world hit. A miss holds nothing and retries later.
	protected bool AnchorOnBody(IEntity owner, PM_MooringLineState state, int index, vector mouth, vector leadInWorld)
	{
		state.m_vAnchor = mouth + leadInWorld * state.m_fAnchorDistance;
		state.m_AnchorBody = null;
		IEntity body;
		float distance;
		if (!TraceLead(owner, mouth, leadInWorld, FASTENER_TRACE_BACKOFF, state.m_fAnchorDistance, state.m_vAnchor, body, distance))
		{
			Print(string.Format("PM_MooringComponent: %1 fastener %2 met nothing within %3 m down the lead from %4; unfastened until it does", owner.GetName(), index, state.m_fAnchorDistance, mouth), LogLevel.DEBUG);
			return false;
		}

		string met = "terrain, fixed";
		if (body)
		{
			met = string.Format("static %1, fixed", body.GetName());
			Physics bodyPhysics = body.GetPhysics();
			if (bodyPhysics && bodyPhysics.IsDynamic())
			{
				state.m_AnchorBody = body;
				state.m_vAnchorInBody = body.CoordToLocal(state.m_vAnchor);
				met = "body " + body.GetName();
			}
		}

		Print(string.Format("PM_MooringComponent: %1 fastener %2 anchored on %3 at %4, %5 m down the lead", owner.GetName(), index, met, state.m_vAnchor, distance), LogLevel.NORMAL);
		return true;
	}

	//! Traces a fastener's lead for what it fastens to, from backoff metres up the lead from the mouth,
	//! so a mouth sitting inside a deck still finds the deck, to reach metres down it. Gives the point
	//! met, the entity met or null for terrain, and the distance from the mouth down the lead, negative
	//! for a surface above the mouth. False when nothing is met.
	protected bool TraceLead(IEntity owner, vector mouth, vector leadInWorld, float backoff, float reach, out vector hit, out IEntity body, out float distance)
	{
		TraceParam param = new TraceParam();
		param.Start = mouth - leadInWorld * backoff;
		param.End = mouth + leadInWorld * reach;
		param.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		param.Exclude = owner;
		param.LayerMask = EPhysicsLayerPresets.Projectile;
		float fraction = owner.GetWorld().TraceMove(param, FilterAnchorBody);
		if (fraction >= 1)
			return false;

		hit = param.Start + (param.End - param.Start) * fraction;
		body = param.TraceEnt;
		distance = fraction * (backoff + reach) - backoff;
		return true;
	}

	//! Server, once the points are read: places a body whose fasteners have seat heights so each sits
	//! that far above what its lead meets. The placed position and heading stay; the height, pitch
	//! and roll come from a plane fitted through the fasteners' required shifts, so a bridge placed a
	//! metre above a dock, or tilted, starts where its bolts hold it. Fasteners that meet nothing within
	//! PLACEMENT_REACH are left out. The fitted pose then rises until the hull clears the static
	//! obstacles under it that stop characters. Returns false while none is met, true once placed or
	//! when no fastener has a seat height.
	protected bool PlaceAtFasteners(IEntity owner, Physics physics)
	{
		bool seats;
		vector transform[4];
		owner.GetWorldTransform(transform);
		array<float> alongZ = {};
		array<float> alongX = {};
		array<float> shifts = {};
		// Fasteners on a moving body keep their seats while the hull clears obstacles; those on
		// fixed ground may rise while their leads still reach it.
		array<float> heldZ = {};
		array<float> groundZ = {};
		array<float> groundReach = {};
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			if (!state.IsFastener() || state.m_fSeatHeight < 0)
				continue;
			seats = true;
			vector lead = transform[0] * state.m_vLead[0] + transform[1] * state.m_vLead[1] + transform[2] * state.m_vLead[2];
			lead.Normalize();
			vector mouth = PM_GuidedPull.ModelPointInWorld(owner, state.m_vMouth);
			vector hit;
			IEntity body;
			float distance;
			if (!TraceLead(owner, mouth, lead, PLACEMENT_REACH, PLACEMENT_REACH, hit, body, distance))
				continue;
			// The shift that puts the mouth its seat height up the lead from the surface, taken vertically.
			vector seated = hit - lead * state.m_fSeatHeight;
			alongZ.Insert(state.m_vMouth[2]);
			alongX.Insert(state.m_vMouth[0]);
			shifts.Insert(seated[1] - mouth[1]);
			if (body && body.GetPhysics() && body.GetPhysics().IsDynamic())
			{
				heldZ.Insert(state.m_vMouth[2]);
				continue;
			}
			groundZ.Insert(state.m_vMouth[2]);
			groundReach.Insert(state.m_fAnchorDistance - state.m_fSeatHeight);
		}
		if (!seats)
			return true;
		if (shifts.IsEmpty())
			return false;

		// Height and pitch from a line through the shifts along the body's length; roll from what is
		// left across its width. Ends closer than a metre share one value.
		int count = shifts.Count();
		float sumZ, sumZZ, sumS, sumZS;
		for (int at = 0; at < count; at++)
		{
			sumZ += alongZ[at];
			sumZZ += alongZ[at] * alongZ[at];
			sumS += shifts[at];
			sumZS += alongZ[at] * shifts[at];
		}
		float lift = sumS / count;
		float pitchSlope;
		float spreadZ = count * sumZZ - sumZ * sumZ;
		if (spreadZ > count * count)
		{
			pitchSlope = (count * sumZS - sumZ * sumS) / spreadZ;
			lift = (sumS - pitchSlope * sumZ) / count;
		}
		float rollSlope;
		float sumXX, sumXR;
		for (int at = 0; at < count; at++)
		{
			float residual = shifts[at] - lift - pitchSlope * alongZ[at];
			sumXX += alongX[at] * alongX[at];
			sumXR += alongX[at] * residual;
		}
		if (sumXX > count)
			rollSlope = sumXR / sumXX;
		RideOverObstacles(owner, transform, heldZ, groundZ, groundReach, rollSlope, lift, pitchSlope);

		// Tilt the body by the fitted slopes and lift its origin. Positive pitch raises its +Z end
		// and positive roll lowers its +X end.
		vector angles = Math3D.MatrixToAngles(transform);
		angles[1] = angles[1] + Math.Atan2(pitchSlope, 1) * Math.RAD2DEG;
		angles[2] = angles[2] - Math.Atan2(rollSlope, 1) * Math.RAD2DEG;
		vector placed[4];
		Math3D.AnglesToMatrix(angles, placed);
		placed[3] = transform[3] + Vector(0, lift, 0);
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		owner.SetTransform(placed);
		owner.Update();
		physics.SetVelocity(vector.Zero);
		physics.SetAngularVelocity(vector.Zero);
		Print(string.Format("PM_MooringComponent: %1 placed at %2 seated fasteners at t=%3: lifted %4 m, pitched %5 and rolled %6 degrees from %7", owner.GetName(), count, m_fSimulatedTime, lift, Math.Atan2(pitchSlope, 1) * Math.RAD2DEG, Math.Atan2(rollSlope, 1) * Math.RAD2DEG, transform[3]), LogLevel.NORMAL);
		return true;
	}

	//! Raises a fitted pose until the hull clears every static obstacle under it that stops a
	//! character. Fasteners on a moving body keep their seats, so the hull pitches about them; with
	//! none it lifts. An obstacle it cannot clear is logged and stays in the hull.
	protected void RideOverObstacles(IEntity owner, vector transform[4], array<float> heldZ, array<float> groundZ, array<float> groundReach, float rollSlope, inout float lift, inout float pitchSlope)
	{
		array<int> columnObstacles = {};
		array<float> columnZ = {};
		array<float> rises = {};
		MeasureHullObstacles(owner, transform, lift, pitchSlope, rollSlope, columnObstacles, columnZ, rises);
		if (rises.IsEmpty())
		{
			m_aHullObstacles.Clear();
			return;
		}

		string failure;
		float liftChange;
		float slopeChange;
		if (heldZ.IsEmpty())
		{
			foreach (float columnRise : rises)
				liftChange = Math.Max(liftChange, columnRise);
		}
		else
		{
			// Pitching about the held fasteners raises a column by the slope change times its lever.
			float pivotZ;
			float heldMin = heldZ[0];
			float heldMax = heldZ[0];
			foreach (float held : heldZ)
			{
				pivotZ += held / heldZ.Count();
				heldMin = Math.Min(heldMin, held);
				heldMax = Math.Max(heldMax, held);
			}
			if (heldMax - heldMin > 1)
				failure = "the fasteners moving bodies hold are more than a metre apart along it";
			float minusSide;
			float plusSide;
			foreach (int column, float needed : rises)
			{
				float lever = columnZ[column] - pivotZ;
				if (Math.AbsFloat(lever) < 1)
					failure = "an obstacle lies under the fasteners a moving body holds";
				else if (lever < 0)
					minusSide = Math.Min(minusSide, needed / lever);
				else
					plusSide = Math.Max(plusSide, needed / lever);
			}
			if (minusSide < 0 && plusSide > 0)
				failure = "the hull would have to pitch both ways about the fasteners a moving body holds";
			slopeChange = minusSide + plusSide;
			liftChange = -slopeChange * pivotZ;
		}
		foreach (int fastener, float fastenerZ : groundZ)
		{
			float rise = liftChange + slopeChange * fastenerZ;
			if (rise > groundReach[fastener])
				failure = string.Format("a fastener on fixed ground would rise %1 m, past the %2 m its lead reaches", rise, groundReach[fastener]);
		}

		// Each obstacle once, at its deepest column.
		array<float> deepest = {};
		deepest.Resize(m_aHullObstacles.Count());
		foreach (int at, int obstacleIndex : columnObstacles)
			deepest[obstacleIndex] = Math.Max(deepest[obstacleIndex], rises[at]);
		foreach (int index, IEntity obstacle : m_aHullObstacles)
		{
			if (deepest[index] <= 0)
				continue;
			string name = "terrain";
			vector position = transform[3];
			if (obstacle)
			{
				name = obstacle.GetName();
				position = obstacle.GetOrigin();
				if (name.IsEmpty() && obstacle.GetPrefabData())
					name = obstacle.GetPrefabData().GetPrefabName();
			}
			if (failure.IsEmpty())
				Print(string.Format("PM_MooringComponent: %1 rides over %2 at %3, requiring %4 m more hull clearance", owner.GetName(), name, position, deepest[index]), LogLevel.NORMAL);
			else
				Print(string.Format("PM_MooringComponent: %1 cannot ride over %2 at %3, requiring %4 m more hull clearance: %5", owner.GetName(), name, position, deepest[index], failure), LogLevel.ERROR);
		}
		m_aHullObstacles.Clear();
		if (!failure.IsEmpty())
			return;
		lift += liftChange;
		pitchSlope += slopeChange;
	}

	//! Clear both the mesh and solid support shapes against terrain and static obstacles.
	//! For each obstacle the query finds, vertical columns HULL_COLUMN_SPACING apart over the part of
	//! the footprint it covers give how far the fitted pose must rise there for both to clear its top.
	protected void MeasureHullObstacles(IEntity owner, vector transform[4], float lift, float pitchSlope, float rollSlope, array<int> columnObstacles, array<float> columnZ, array<float> rises)
	{
		vector mins, maxs;
		owner.GetBounds(mins, maxs);
		// The fitted pose may sit up to the placement reach above or below this one.
		vector reach = Vector(0, PLACEMENT_REACH, 0);
		m_aHullObstacles.Clear();
		BaseWorld world = owner.GetWorld();
		world.QueryEntitiesByOBB(mins - reach, maxs + reach, transform, AddHullObstacle, null, EQueryEntitiesFlags.ALL);
		m_aHullObstacles.Insert(null); // Terrain spans the whole footprint.

		TraceParam mesh = new TraceParam();
		mesh.Flags = TraceFlags.ENTS;
		mesh.Include = owner;
		mesh.TargetLayers = EPhysicsLayerDefs.Static;
		TraceParam solid = new TraceParam();
		solid.Flags = TraceFlags.ENTS;
		solid.Include = owner;
		solid.TargetLayers = EPhysicsLayerDefs.Dynamic;
		TraceParam top = new TraceParam();
		top.Flags = TraceFlags.ENTS;
		top.LayerMask = EPhysicsLayerPresets.Character;
		vector right = transform[0];
		vector forward = transform[2];
		foreach (int index, IEntity obstacle : m_aHullObstacles)
		{
			// The obstacle's world bounds as body-local x and z ranges, clipped to the hull's.
			vector low, high;
			float minX = mins[0];
			float maxX = maxs[0];
			float minZ = mins[2];
			float maxZ = maxs[2];
			if (obstacle)
			{
				obstacle.GetWorldBounds(low, high);
				vector half = (high - low) * 0.5;
				vector centre = owner.CoordToLocal((low + high) * 0.5);
				float reachX = Math.AbsFloat(right[0]) * half[0] + Math.AbsFloat(right[1]) * half[1] + Math.AbsFloat(right[2]) * half[2];
				float reachZ = Math.AbsFloat(forward[0]) * half[0] + Math.AbsFloat(forward[1]) * half[1] + Math.AbsFloat(forward[2]) * half[2];
				minX = Math.Max(centre[0] - reachX, minX);
				maxX = Math.Min(centre[0] + reachX, maxX);
				minZ = Math.Max(centre[2] - reachZ, minZ);
				maxZ = Math.Min(centre[2] + reachZ, maxZ);
			}
			if (minX > maxX || minZ > maxZ)
				continue;

			int countX = Math.Ceil((maxX - minX) / HULL_COLUMN_SPACING);
			int countZ = Math.Ceil((maxZ - minZ) / HULL_COLUMN_SPACING);
			float stepX = (maxX - minX) / Math.Max(countX, 1);
			float stepZ = (maxZ - minZ) / Math.Max(countZ, 1);
			top.Include = obstacle;
			for (int ix = 0; ix <= countX; ix++)
			{
				for (int iz = 0; iz <= countZ; iz++)
				{
					float x = minX + stepX * ix;
					float z = minZ + stepZ * iz;
					vector column = transform[3] + right * x + forward * z;
					vector below = column + Vector(0, mins[1] - 1, 0);
					vector above = column + Vector(0, maxs[1] + 1, 0);
					mesh.Start = below;
					mesh.End = above;
					solid.Start = below;
					solid.End = above;
					float meshHit = world.TraceMove(mesh, null);
					float solidHit = world.TraceMove(solid, null);
					if (meshHit >= 1 && solidHit >= 1)
						continue;

					float surface = world.GetSurfaceY(column[0], column[2]);
					if (obstacle)
					{
						top.Start = Vector(column[0], high[1] + 0.1, column[2]);
						top.End = Vector(column[0], low[1] - 0.1, column[2]);
						float topHit = world.TraceMove(top, null);
						if (topHit >= 1)
							continue;
						surface = top.Start[1] + (top.End[1] - top.Start[1]) * topHit;
					}
					// Where this column's undersides sit once the fitted lift, pitch and roll apply.
					float shift = lift + pitchSlope * z + rollSlope * x;
					float rise = -1;
					if (meshHit < 1)
						rise = surface + MESH_CLEARANCE - below[1] - (above[1] - below[1]) * meshHit - shift;
					if (solidHit < 1)
						rise = Math.Max(rise, surface + HULL_CLEARANCE - below[1] - (above[1] - below[1]) * solidHit - shift);
					if (rise <= 0)
						continue;
					columnObstacles.Insert(index);
					columnZ.Insert(z);
					rises.Insert(rise);
				}
			}
		}
	}

	//! Placement query: static bodies other than the terrain may hold up the hull. Moving bodies and
	//! what they carry, vehicles, characters, fittings and the body's own parts do not.
	protected bool AddHullObstacle(IEntity entity)
	{
		if (GenericTerrainEntity.Cast(entity) || !entity.GetPhysics() || !FilterAnchorBody(entity))
			return true;
		IEntity ancestor = entity;
		while (ancestor)
		{
			Physics physics = ancestor.GetPhysics();
			if (physics && physics.IsDynamic())
				return true;
			ancestor = ancestor.GetParent();
		}
		m_aHullObstacles.Insert(entity);
		return true;
	}

	//! Keeps vehicles and characters from serving as anchors: a bolt driven into a truck parked on
	//! the deck would tie the bridge to the truck. Fittings are not anchors either, so a trace passes
	//! through another body's hinge plate or mount to the body itself, and neither are the moored
	//! body's own parts.
	protected bool FilterAnchorBody(notnull IEntity entity)
	{
		IEntity mooringBody = GetMooringBody();
		IEntity ancestor = entity;
		while (ancestor)
		{
			if (ancestor == mooringBody || Vehicle.Cast(ancestor) || ChimeraCharacter.Cast(ancestor) || ancestor.FindComponent(PM_FittingComponent))
				return false;
			ancestor = ancestor.GetParent();
		}
		return true;
	}

	//! Records every cable and its endpoint binding for local rendering. Fasteners
	//! draw no rope; manual cables to another body still draw normally.
	protected void RecordRopeLines(IEntity owner)
	{
		// Boat anchor models also use endpoint data when the cable renderer is disabled.
		// Do not publish an unusable body ID while a newly spawned endpoint is
		// awaiting replication registration. The physical reference stays fixed.
		foreach (PM_MooringLineState pending : m_aStates)
		{
			if (pending.m_bSnapped || pending.IsFastener() || !pending.m_AnchorBody || pending.m_AnchorBody.IsDeleted())
				continue;
			RplComponent bodyReplication = RplComponent.Cast(pending.m_AnchorBody.FindComponent(RplComponent));
			if (bodyReplication && !bodyReplication.Id().IsValid())
				return;
		}
		m_aRopeLines.Clear();
		m_aRopeAnchorBodyIds.Clear();
		m_aRopeAnchorInBody.Clear();
		m_aRopeMovingAnchors.Clear();

		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			if (state.IsFastener())
				continue;

			m_aRopeLines.Insert(state.m_vAnchor[0]);
			m_aRopeLines.Insert(state.m_vAnchor[1]);
			m_aRopeLines.Insert(state.m_vAnchor[2]);
			m_aRopeLines.Insert(state.m_vMouth[0]);
			m_aRopeLines.Insert(state.m_vMouth[1]);
			m_aRopeLines.Insert(state.m_vMouth[2]);
			m_aRopeLines.Insert(state.m_fRestLength);
			m_aRopeLines.Insert(index);
			RplId anchorId = RplId.Invalid();
			if (state.m_AnchorBody && !state.m_AnchorBody.IsDeleted())
			{
				RplComponent rpl = RplComponent.Cast(state.m_AnchorBody.FindComponent(RplComponent));
				if (rpl)
					anchorId = rpl.Id();
			}
			m_aRopeAnchorBodyIds.Insert(anchorId);
			m_aRopeAnchorInBody.Insert(state.m_vAnchorInBody);
			m_aRopeMovingAnchors.Insert(state.m_bDynamicAnchor);
		}

		m_bRopeDataRecorded = true;
		Replication.BumpMe();
	}

	//! Update endpoint coordinates without rebuilding ropes or changing deployment revisions.
	//! A final update after stopping is still sent; zero movement sends nothing.
	protected void PublishGroundAnchorPositions(bool force = false)
	{
		if (!m_bRopeDataRecorded || (!force && m_fSimulatedTime < m_fNextAnchorSnapshot))
			return;
		m_fNextAnchorSnapshot = m_fSimulatedTime + ANCHOR_SNAPSHOT_INTERVAL;
		bool changed;
		for (int at = 0; at + ROPE_STRIDE <= m_aRopeLines.Count(); at += ROPE_STRIDE)
		{
			int line = m_aRopeLines[at + 7];
			if (line < 0 || line >= m_aStates.Count())
				continue;
			PM_MooringLineState state = m_aStates[line];
			if (GetGroundAnchorMass(state) <= 0)
				continue;
			vector recorded = Vector(m_aRopeLines[at], m_aRopeLines[at + 1], m_aRopeLines[at + 2]);
			if (vector.DistanceSq(recorded, state.m_vAnchor) < 0.000001)
				continue;
			m_aRopeLines[at] = state.m_vAnchor[0];
			m_aRopeLines[at + 1] = state.m_vAnchor[1];
			m_aRopeLines[at + 2] = state.m_vAnchor[2];
			changed = true;
		}
		if (changed)
			Replication.BumpMe();
	}

	protected void ClearAnchorInterpolation()
	{
		m_aVisualAnchorStarts.Clear();
		m_aVisualAnchorTargets.Clear();
	}

	void OnRopeLinesChanged()
	{
		int rows = m_aRopeLines.Count() / ROPE_STRIDE;
		float blend = Math.Clamp((m_fFrameTime - m_fAnchorSnapshotReceivedAt) / ANCHOR_SNAPSHOT_INTERVAL, 0, 1);
		bool initialize = m_aVisualAnchorTargets.Count() != rows;
		m_aVisualAnchorStarts.Resize(rows);
		m_aVisualAnchorTargets.Resize(rows);
		for (int row = 0; row < rows; row++)
		{
			int at = row * ROPE_STRIDE;
			vector target = Vector(m_aRopeLines[at], m_aRopeLines[at + 1], m_aRopeLines[at + 2]);
			vector start = target;
			if (!initialize)
				start = m_aVisualAnchorStarts[row] + (m_aVisualAnchorTargets[row] - m_aVisualAnchorStarts[row]) * blend;
			m_aVisualAnchorStarts[row] = start;
			m_aVisualAnchorTargets[row] = target;
		}
		m_fAnchorSnapshotReceivedAt = m_fFrameTime;
	}

	//! The authority may use its live body pointer. Clients resolve replicated IDs
	//! and wait for streamed bodies, so an unresolved moving anchor is never drawn
	//! as if it were a fixed point. Rendering uses interpolated entity transforms.
	protected bool ResolveVisualAnchor(int row, out vector anchor)
	{
		int at = row * ROPE_STRIDE;
		if (at + ROPE_STRIDE > m_aRopeLines.Count() || row >= m_aRopeMovingAnchors.Count())
			return false;
		anchor = Vector(m_aRopeLines[at], m_aRopeLines[at + 1], m_aRopeLines[at + 2]);
		if (!m_aRopeMovingAnchors[row])
		{
			if (!Replication.IsClient())
			{
				int line = m_aRopeLines[at + 7];
				if (line >= 0 && line < m_aStates.Count())
					anchor = m_aStates[line].m_vAnchor;
			}
			else if (row < m_aVisualAnchorTargets.Count())
			{
				float blend = Math.Clamp((m_fFrameTime - m_fAnchorSnapshotReceivedAt) / ANCHOR_SNAPSHOT_INTERVAL, 0, 1);
				anchor = m_aVisualAnchorStarts[row] + (m_aVisualAnchorTargets[row] - m_aVisualAnchorStarts[row]) * blend;
			}
			return true;
		}
		IEntity body = ResolveAnchorBody(row);
		if (!body)
			return false;
		anchor = body.CoordToParent(m_aRopeAnchorInBody[row]);
		return true;
	}

	//! The body a rope's moving endpoint rides on, or null while it is missing on this machine.
	protected IEntity ResolveAnchorBody(int row)
	{
		int at = row * ROPE_STRIDE;
		if (at + ROPE_STRIDE > m_aRopeLines.Count() || row >= m_aRopeAnchorBodyIds.Count() || row >= m_aRopeAnchorInBody.Count())
			return null;
		IEntity body;
		if (!Replication.IsClient())
		{
			int line = m_aRopeLines[at + 7];
			if (line >= 0 && line < m_aStates.Count())
				body = m_aStates[line].m_AnchorBody;
		}
		if (!body && m_aRopeAnchorBodyIds[row].IsValid())
		{
			RplComponent rpl = RplComponent.Cast(Replication.FindItem(m_aRopeAnchorBodyIds[row]));
			if (rpl)
				body = rpl.GetEntity();
		}
		if (!body || body.IsDeleted())
			return null;
		return body;
	}

	protected bool IsMovingRope(int row)
	{
		return row < m_aRopeMovingAnchors.Count() && m_aRopeMovingAnchors[row];
	}

	protected bool IsLineSnapped(int line)
	{
		return (m_iSnappedLines & (1 << line)) != 0;
	}

	protected int FindLineIndexForPoint(IEntity pointEntity)
	{
		if (!pointEntity || pointEntity.IsDeleted())
			return -1;
		if (!m_bPointsRead)
		{
			IEntity body = GetMooringBody();
			if (!body || body.IsDeleted())
				return -1;
			CollectPoints(body);
		}
		foreach (int index, IEntity knownPoint : m_aPoints)
		{
			if (knownPoint == pointEntity)
				return index;
		}
		return -1;
	}

	//! Reconstruct client sockets from replicated anchors and lengths.
	protected bool UpdateClientMooringVisuals(IEntity owner)
	{
		if (!m_bPointsRead)
			CollectPoints(owner);

		// Replication can arrive before every nested point. Do not lock a rope
		// to a fallback body offset while its socket is still being constructed.
		if (!m_bRopesSpawned)
		{
			int highestLine = -1;
			for (int row = 0; row + ROPE_STRIDE <= m_aRopeLines.Count(); row += ROPE_STRIDE)
				highestLine = Math.Max(highestLine, m_aRopeLines[row + 7]);
			if (highestLine >= m_aStates.Count())
				CollectPoints(owner);
			if (highestLine >= m_aStates.Count())
				return false;
		}

		// Anchors and lengths come only from the server. Local body interpolation
		// determines presentation; frame updates never change server spring state.
		vector bodyWorld[4];
		owner.GetWorldTransform(bodyWorld);
		m_iSwivelTick++;
		for (int at = 0; at + ROPE_STRIDE <= m_aRopeLines.Count(); at += ROPE_STRIDE)
		{
			int lineIndex = m_aRopeLines[at + 7];
			if (lineIndex < 0 || lineIndex >= m_aStates.Count())
				continue;

			PM_MooringLineState visualState = m_aStates[lineIndex];
			if (!visualState.m_Socket)
				continue;

			// A reset line swivels again from its hanging pose.
			if (visualState.m_bSocketReleased && !IsLineSnapped(lineIndex))
				visualState.m_bSocketReleased = false;
			if (visualState.m_bSocketReleased)
				continue;

			// The broken-line pose is fixed to the body, so it is applied once at any distance.
			if (IsLineSnapped(lineIndex))
			{
				visualState.m_vMouth = visualState.m_Socket.Release();
				visualState.m_bSocketReleased = true;
				continue;
			}

			if (!m_bShowsVisuals || (m_iSwivelTick + lineIndex) % SWIVEL_INTERVAL != 0)
				continue;

			vector anchor;
			if (!ResolveVisualAnchor(at / ROPE_STRIDE, anchor))
				continue;
			visualState.m_vAnchor = anchor;
			visualState.m_vMouth = visualState.m_Socket.UpdateForAnchor(bodyWorld, anchor, RopeDrawnLength(at / ROPE_STRIDE));
		}
		return m_bPointsRead;
	}

	protected bool IsCameraWithinDrawDistance(IEntity owner)
	{
		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		return vector.DistanceSq(camera[3], owner.GetOrigin()) <= DRAW_DISTANCE * DRAW_DISTANCE;
	}

	//! Sleep only when released ropes need no cleanup; a reset wakes FRAME again.
	protected bool HasFinishedVisuals()
	{
		if (!m_bPointsRead || m_aStates.IsEmpty())
			return false;

		for (int line = 0; line < m_aStates.Count(); line++)
		{
			if (!IsLineSnapped(line))
				return false;
		}

		// A released rope on a moving endpoint still has to go when that body does.
		foreach (int index, PM_MooringRope rope : m_aRopes)
		{
			if (rope.m_Anchor && (rope.m_fReleasedAt < 0 || m_fSnappedRopeLinger > 0 || IsMovingRope(index)))
				return false;
		}
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		FlushSnapEffects();
		InitializeSettings();
		m_fFrameTime += timeSlice;
		m_bShowsVisuals = IsCameraWithinDrawDistance(owner);
		// A client's copy only shows the replicated pose. Simulating, it gathers speed that nothing
		// on the client takes away (gravity, its own buoyancy without the server's lines) and draws up
		// to a physics step of it off that pose. Its first frame comes after its fittings merged.
		if (m_bHoldClientCopy)
		{
			m_bHoldClientCopy = false;
			Physics physics = owner.GetPhysics();
			if (physics && physics.IsDynamic())
				physics.ChangeSimulationState(SimulationState.COLLISION);
		}
		if (Replication.IsClient() && !UpdateClientMooringVisuals(owner))
			return;

		if (!m_RopeAnchorPrefab.IsEmpty() && !UpdateRopes(owner))
			return;

		if (HasFinishedVisuals())
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
	}

	//! Ropes draw and hide themselves by camera distance, and a rope on a moving endpoint follows
	//! its body by itself. This spawns them, removes a moving endpoint's rope while its body is
	//! missing and spawns it again when the body returns, releases ropes and deletes them. Each rope
	//! waits on its own anchor; the others draw meanwhile. Returns false until the server has
	//! recorded the lines.
	protected bool UpdateRopes(IEntity owner)
	{
		if (!m_bRopesSpawned)
		{
			if (m_aRopeLines.IsEmpty() || !m_bPointsRead)
				return false;
			SpawnRopes(owner);
		}

		foreach (int index, PM_MooringRope rope : m_aRopes)
		{
			bool snapped = IsLineSnapped(m_aRopeLines[index * ROPE_STRIDE + 7]);
			if (rope.m_bSnapped && !snapped)
			{
				// The line was reset: its released rope goes, and a new one winches in.
				DeleteRope(rope);
				rope.m_fReleasedAt = -1;
				rope.m_bWaitingForAnchor = true;
				rope.m_bWinchIn = true;
			}
			rope.m_bSnapped = snapped;
			if (!rope.m_Anchor)
			{
				// A line that snaps before its anchor can be placed is never drawn.
				vector waitingAnchor;
				if (rope.m_bWaitingForAnchor && !snapped && ResolveVisualAnchor(index, waitingAnchor))
					SpawnRope(owner, LoadPrefab(owner, m_RopeAnchorPrefab, "rope anchor"), index, rope);
				continue;
			}

			if (IsMovingRope(index))
			{
				IEntity headBody = ResolveAnchorBody(index);
				if (!headBody)
				{
					// A released rope only lingers, so it goes with its body. An intact one
					// waits for the body to stream back in and is spawned on it again.
					DeleteRope(rope);
					rope.m_bWaitingForAnchor = !snapped;
					continue;
				}

				if (headBody != rope.m_HeadBody)
				{
					rope.m_Rope.PinAnchorAtOffset(headBody, m_aRopeAnchorInBody[index]);
					rope.m_HeadBody = headBody;
				}
			}
			else if (!snapped || rope.m_fReleasedAt < 0)
			{
				vector groundAnchor;
				if (snapped)
				{
					int at = index * ROPE_STRIDE;
					groundAnchor = Vector(m_aRopeLines[at], m_aRopeLines[at + 1], m_aRopeLines[at + 2]);
					rope.m_Anchor.SetOrigin(groundAnchor);
				}
				else if (ResolveVisualAnchor(index, groundAnchor))
					rope.m_Anchor.SetOrigin(groundAnchor);
			}

			if (rope.m_fReleasedAt < 0)
			{
				if (snapped)
				{
					rope.m_Rope.ReleaseTail();
					rope.m_fReleasedAt = m_fFrameTime;
					rope.m_fWinchPullTime = 0;
				}
				else if (rope.m_fWinchPullTime > 0)
					rope.m_Rope.SetLength(RopeDrawnLength(index), 0);

				continue;
			}

			if (m_fSnappedRopeLinger > 0 && m_fFrameTime - rope.m_fReleasedAt >= m_fSnappedRopeLinger)
				DeleteRope(rope);
		}
		return true;
	}

	//! The length a rope is drawn at: its rest length, or while it reels in after a reset, a length on
	//! the same smooth ramp as the server's winch. Ends the reel-in once it is done.
	protected float RopeDrawnLength(int row)
	{
		float restLength = m_aRopeLines[row * ROPE_STRIDE + 6];
		if (row >= m_aRopes.Count())
			return restLength;

		PM_MooringRope rope = m_aRopes[row];
		if (rope.m_fWinchPullTime <= 0)
			return restLength;

		float ramp = Math.Clamp((m_fFrameTime - rope.m_fWinchStartedAt) / rope.m_fWinchPullTime, 0, 1);
		if (ramp >= 1)
		{
			rope.m_fWinchPullTime = 0;
			return restLength;
		}

		float paidOut = 1 - ramp * ramp * (3 - 2 * ramp);
		return restLength + (rope.m_fWinchFromLength - restLength) * paidOut;
	}

	protected ResourceName GetCableMaterial() { return m_CableMaterial; }

	//! Gives every recorded line its rope and spawns each one whose anchor can be placed now. A line
	//! that snapped before this machine drew it gets no rope.
	protected void SpawnRopes(IEntity owner)
	{
		m_bRopesSpawned = true;
		Resource resource = LoadPrefab(owner, m_RopeAnchorPrefab, "rope anchor");
		if (!resource)
			return;

		int ropes = m_aRopeLines.Count() / ROPE_STRIDE;
		for (int index = 0; index < ropes; index++)
		{
			PM_MooringRope rope = new PM_MooringRope();
			m_aRopes.Insert(rope);
			rope.m_bSnapped = IsLineSnapped(m_aRopeLines[index * ROPE_STRIDE + 7]);
			if (!rope.m_bSnapped && !SpawnRope(owner, resource, index, rope))
				return;
		}
	}

	//! Spawns the rope anchor prefab locally on one recorded anchor and ties its rope to the socket
	//! mouth. A rope whose anchor cannot be placed yet, such as a moving endpoint whose body has not
	//! streamed in, is marked as waiting instead. Returns false when the prefab carries no rope.
	protected bool SpawnRope(IEntity owner, Resource resource, int index, PM_MooringRope rope)
	{
		vector anchorPosition;
		rope.m_bWaitingForAnchor = !ResolveVisualAnchor(index, anchorPosition);
		if (rope.m_bWaitingForAnchor || !resource)
			return true;

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = anchorPosition;
		IEntity anchor = GetGame().SpawnEntityPrefabLocal(resource, owner.GetWorld(), params);
		if (!anchor)
		{
			Print(string.Format("PM_MooringComponent: %1 could not spawn the rope anchor of rope %2", owner.GetName(), index), LogLevel.WARNING);
			rope.m_bWaitingForAnchor = true;
			return true;
		}

		PhysicsRopeComponent ropeComponent = PhysicsRopeComponent.Cast(anchor.FindComponent(PhysicsRopeComponent));
		if (!ropeComponent)
		{
			Print(string.Format("PM_MooringComponent: %1 rope anchor prefab %2 has no PhysicsRopeComponent", owner.GetName(), m_RopeAnchorPrefab), LogLevel.WARNING);
			delete anchor;
			return false;
		}

		int at = index * ROPE_STRIDE;
		// The spring decides when a line parts; the rope's own tension break stays off.
		PM_LocalRopeComponent localRope = PM_LocalRopeComponent.Cast(ropeComponent);
		if (localRope)
			localRope.SetCableMaterial(GetCableMaterial());
		ropeComponent.SetBreakTension(-1);
		ropeComponent.SetLength(m_aRopeLines[at + 6], 0);
		// A moving endpoint carries the rope's head with it from here on; a fixed one
		// stays where the anchor entity was spawned.
		if (IsMovingRope(index))
		{
			rope.m_HeadBody = ResolveAnchorBody(index);
			ropeComponent.PinAnchorAtOffset(rope.m_HeadBody, m_aRopeAnchorInBody[index]);
		}
		int lineIndex = m_aRopeLines[at + 7];
		vector mouth = owner.CoordToParent(Vector(m_aRopeLines[at + 3], m_aRopeLines[at + 4], m_aRopeLines[at + 5]));
		if (lineIndex >= 0 && lineIndex < m_aStates.Count() && m_aStates[lineIndex].m_Socket)
		{
			IEntity socket = m_aStates[lineIndex].m_Socket.GetOwner();
			ropeComponent.PinTailAtOffset(socket, Vector(m_aStates[lineIndex].m_fMouthDistance, 0, 0));
			mouth = socket.CoordToParent(Vector(m_aStates[lineIndex].m_fMouthDistance, 0, 0));
		}
		else
			ropeComponent.PinTailAtOffset(owner, Vector(m_aRopeLines[at + 3], m_aRopeLines[at + 4], m_aRopeLines[at + 5]));

		// A reset cable reconnects at its present span and reels in over its point's pull time, on the
		// server's ramp; UpdateRopes shortens it each frame.
		float span = vector.Distance(anchorPosition, mouth);
		if (rope.m_bWinchIn && span > m_aRopeLines[at + 6] && lineIndex >= 0 && lineIndex < m_aStates.Count() && m_aStates[lineIndex].m_Point)
		{
			rope.m_fWinchFromLength = span;
			rope.m_fWinchStartedAt = m_fFrameTime;
			rope.m_fWinchPullTime = Math.Max(0.1, m_aStates[lineIndex].m_Point.GetPullTime());
			ropeComponent.SetLength(span, 0);
		}
		rope.m_bWinchIn = false;
		ropeComponent.SnapToCatenary(anchor);
		rope.m_Anchor = anchor;
		rope.m_Rope = ropeComponent;
		return true;
	}

	//! Defer deletion to avoid modifying locked entities during fixed-frame release.
	protected void DeleteRope(PM_MooringRope rope)
	{
		IEntity anchor = rope.m_Anchor;
		rope.m_Anchor = null;
		rope.m_Rope = null;
		if (anchor && !anchor.IsDeleted())
			GetGame().GetCallqueue().Call(SCR_EntityHelper.DeleteEntityAndChildren, anchor);
	}

	protected void SnapForDamage(IEntity owner)
	{
		if (!m_DamageManager)
			return;

		if (m_DamageManager.GetState() == EDamageState.DESTROYED)
		{
			foreach (int index, PM_MooringLineState state : m_aStates)
			{
				if (!state.m_bSnapped) Snap(owner, index, "body destroyed");
			}
			return;
		}
		float health = m_DamageManager.GetHealthScaled();
		if (health >= 1)
			return;
		int unmanagedCount;
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			if (!HasMountHealth(index))
				unmanagedCount++;
		}
		int snapsDue = Math.Floor((1 - health) * unmanagedCount + 0.001);
		while (m_iDamageSnaps < snapsDue)
		{
			int mostStretched = -1;
			foreach (int index, PM_MooringLineState state : m_aStates)
			{
				if (!state.m_bSnapped && !HasMountHealth(index) && (mostStretched < 0 || state.m_fStretch > m_aStates[mostStretched].m_fStretch))
					mostStretched = index;
			}

			if (mostStretched < 0)
				return;

			m_iDamageSnaps++;
			Snap(owner, mostStretched, string.Format("health %1", health));
		}
	}

	//! Any snap destroys a point with health of its own, so the line is reattached only by a reset.
	protected void Snap(IEntity owner, int index, string reason)
	{
		// A broken rope freezes at the final dragged position, including between snapshots.
		PublishGroundAnchorPositions(true);
		PM_MooringLineState state = m_aStates[index];
		if (state.m_bSnapped)
			return;
		state.m_bSnapped = true;
		state.m_fTension = 0;
		state.m_vDragVelocity = vector.Zero;
		if (!state.IsFastener())
			AdjustSurvivingCableStrength(owner);
		DestroyPin(state);
		m_iSnappedLines = m_iSnappedLines | (1 << index);
		Replication.BumpMe();
		if (state.m_bResetting)
			EndReset(state, false);
		if (state.m_Point)
			state.m_Point.BreakUnderLoad();
		m_fNextSnapDistanceCheck = 0;

		Print(string.Format("PM_MooringComponent: %1 %2 %3 snapped, %4; %5 left", owner.GetName(), state.GetKindName(), index, reason, CountIntactLines()), LogLevel.NORMAL);

		vector mouth = PM_GuidedPull.ModelPointInWorld(owner, state.m_vMouth);
		QueueSnapEffects(mouth);
		Rpc(RpcDo_SnapEffects, mouth);
		if (state.m_Socket)
		{
			state.m_vMouth = state.m_Socket.Release(!System.IsConsoleApp());
			state.m_bSocketReleased = true;
		}
	}

	//! Zero effective strength is distinct from an authored zero Break Strain (breaking disabled).
	protected float CableBreakExtension(PM_MooringLineState state)
	{
		return Math.Max(0, m_fBreakStrain) * state.m_fRestLength * Math.Max(0, 1 + state.m_fBreakStrengthChangePercent * 0.01);
	}

	//! Called once by the authoritative intact-to-snapped transition, for cables only.
	protected void AdjustSurvivingCableStrength(IEntity owner)
	{
		float minimum = Math.Min(m_fSnapStrengthChangeMinPercent, m_fSnapStrengthChangeMaxPercent);
		float maximum = Math.Max(m_fSnapStrengthChangeMinPercent, m_fSnapStrengthChangeMaxPercent);
		if (minimum == 0 && maximum == 0)
			return;

		float change = minimum;
		if (maximum > minimum)
			change = Math.RandomFloat(minimum, maximum);
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			if (state.m_bSnapped || state.IsFastener())
				continue;
			state.m_fBreakStrengthChangePercent += change;
			Print(string.Format("PM_MooringComponent: %1 line %2 strength change=%3 percent, total=%4 percent, break extension=%5 m", owner.GetName(), index, change, state.m_fBreakStrengthChangePercent, CableBreakExtension(state)), LogLevel.NORMAL);
		}
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_SnapEffects(vector position)
	{
		QueueSnapEffects(position);
	}

	//! Physics callbacks must not spawn particles on locked entities. Preserve the break position
	//! for the next frame on each rendering peer; the broadcast is not replayed to late joiners.
	protected void QueueSnapEffects(vector position)
	{
		if (System.IsConsoleApp())
			return;
		m_aPendingSnapEffects.Insert(position);
		ResumeVisuals(GetOwner());
	}

	protected void FlushSnapEffects()
	{
		if (m_aPendingSnapEffects.IsEmpty())
			return;
		// A first-deployment snap RPC can arrive before the client's first visual frame.
		InitializeSettings();
		if (m_SnapEffect)
		{
			foreach (vector position : m_aPendingSnapEffects)
				m_SnapEffect.Play(GetOwner().GetWorld(), position);
		}
		m_aPendingSnapEffects.Clear();
	}

	protected void LogLines(IEntity owner, float timeSlice, float mass, vector velocityBeforeLines, vector velocityAfterLines, vector submittedImpulse)
	{
		m_fLogTime += timeSlice;
		if (m_fLogTime < 1)
			return;

		m_fLogTime = 0;
		string lines;
		foreach (int index, PM_MooringLineState state : m_aStates)
		{
			if (state.m_bSnapped)
				lines += string.Format(" %1:snapped", index);
			else
			{
				lines += string.Format(" %1:%2m/%3kN", index, state.m_fStretch, state.m_fTension * 0.001);
				if (state.m_fInverseMassAlongLine > 0)
					lines += string.Format("/%1kg", 1 / state.m_fInverseMassAlongLine);
			}
		}

		Print(string.Format("PM_MooringComponent: %1 t=%2 origin=%3%4 vBefore=%5 vAfter=%6 impulse=%7 expectedDv=%8", owner.GetName(), m_fSimulatedTime, owner.GetOrigin(), lines, velocityBeforeLines, velocityAfterLines, submittedImpulse, submittedImpulse / mass), LogLevel.NORMAL);
	}
}
