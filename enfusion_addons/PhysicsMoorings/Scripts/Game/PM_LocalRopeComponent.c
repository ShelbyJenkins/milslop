//! Build arc lengths once, then advance segment-end cursors along the nodes in linear time.
//! Whole pieces start at the tail (socket mouth), keeping that visible junction continuous.
//! Leftover length is filled at the head, or covered by overlapping the last whole piece.
class PM_SinglePassRopeRenderer : PhysicsRopeRenderer
{
	//! Leftover shorter than this is left as a gap at the head rather than drawn.
	static const float SMALLEST_FILL = 0.01;

	//! Arc length from the head to each node, refilled every frame without reallocating.
	protected ref array<float> m_aArcLength = {};
	protected ResourceName m_sFillerPrefab;
	protected float m_fFillerLength;
	protected ResourceName m_CableMaterial;
	protected float m_fThicknessScale = 1;
	protected float m_fVisualSegmentLength;
	protected float m_fSegmentOverlap;
	protected ref array<IEntity> m_aFillerSegments = {};

	//! Scale only the cable cross section; longitudinal fitting is independent.
	void SetThicknessScale(float scale)
	{
		m_fThicknessScale = Math.Max(0.01, scale);
	}

	//! Zero keeps the authored whole/filler layout. A positive length subdivides
	//! the curve and fits the whole mesh to each sampled span, including the last.
	void SetVisualSegmentLength(float length)
	{
		m_fVisualSegmentLength = Math.Max(0, length);
	}

	//! Applied to cable pieces when they spawn; end hardware keeps its own material.
	void SetCableMaterial(ResourceName material)
	{
		m_CableMaterial = material;
	}

	//! A short piece of the same cable, prefab and mesh length, that fills the leftover at the head.
	void SetFiller(ResourceName prefab, float length)
	{
		m_sFillerPrefab = prefab;
		m_fFillerLength = length;
	}

	override void UpdateVisuals(PhysicsRopeSimulation sim, ResourceName prefabGuid, IEntity owner, ResourceName endPrefabGuid = ResourceName.Empty)
	{
		if (prefabGuid == string.Empty)
		{
			DestroyEndSegment();
			return;
		}

		int nodeCount = sim.GetNodeCount();
		if (nodeCount < 2)
		{
			DestroyEndSegment();
			return;
		}

		m_aArcLength.Resize(nodeCount);
		m_aArcLength[0] = 0;
		vector previousNode = sim.GetNodePosition(0);
		for (int node = 1; node < nodeCount; node++)
		{
			vector currentNode = sim.GetNodePosition(node);
			m_aArcLength[node] = m_aArcLength[node - 1] + vector.Distance(previousNode, currentNode);
			previousNode = currentNode;
		}
		float ropeLength = m_aArcLength[nodeCount - 1];

		// The base renderer keeps the end piece in the segment array; take it out before resizing.
		DetachEndSegmentFromArray();

		if (m_fVisualSegmentLength > 0)
		{
			float pieceLength = Math.Max(0.01, m_fVisualSegmentLength);
			int pieceCount = Math.Ceil(ropeLength / pieceLength);
			if (!PlaceRun(sim, nodeCount, owner, m_aSegments, prefabGuid, pieceCount, pieceLength, ropeLength, m_fMeshLength, true))
				return;
			if (!PlaceRun(sim, nodeCount, owner, m_aFillerSegments, m_sFillerPrefab, 0, m_fFillerLength, 0))
				return;
			UpdateEndSegment(sim, m_aArcLength, nodeCount, ropeLength, endPrefabGuid, owner);
			return;
		}

		bool hasFiller = m_sFillerPrefab != ResourceName.Empty && m_fFillerLength > 0;
		int wholeCount;
		if (hasFiller)
			wholeCount = Math.Floor(ropeLength / m_fMeshLength);
		else
			wholeCount = Math.Ceil(ropeLength / m_fMeshLength);

		int fillerCount;
		float leftover = ropeLength - wholeCount * m_fMeshLength;
		if (hasFiller && leftover > SMALLEST_FILL)
			fillerCount = Math.Ceil(leftover / m_fFillerLength);

		if (!PlaceRun(sim, nodeCount, owner, m_aSegments, prefabGuid, wholeCount, m_fMeshLength, ropeLength))
			return;
		if (!PlaceRun(sim, nodeCount, owner, m_aFillerSegments, m_sFillerPrefab, fillerCount, m_fFillerLength, leftover))
			return;

		UpdateEndSegment(sim, m_aArcLength, nodeCount, ropeLength, endPrefabGuid, owner);
	}

	override void Destroy()
	{
		super.Destroy();
		foreach (IEntity filler : m_aFillerSegments)
		{
			if (filler)
			{
				filler.ClearFlags(EntityFlags.VISIBLE, false);
				SCR_EntityHelper.DeleteEntityAndChildren(filler);
			}
		}
		m_aFillerSegments.Clear();
	}

	//! Resize and lay pieces from endDistance toward the head. Detailed pieces fit
	//! their actual chord; the legacy whole/filler layout retains its overlap.
	protected bool PlaceRun(PhysicsRopeSimulation sim, int nodeCount, IEntity owner, array<IEntity> pieces, ResourceName prefab, int count, float pieceLength, float endDistance, float authoredLength = 0, bool fitSpan = false)
	{
		Resource pieceResource;
		if (pieces.Count() < count)
		{
			pieceResource = Resource.Load(prefab);
			if (!pieceResource)
			{
				Print("[PhysicsMoorings] couldn't load rope segment prefab: " + prefab, LogLevel.ERROR);
				return false;
			}
		}

		while (pieces.Count() > count)
		{
			int last = pieces.Count() - 1;
			if (pieces[last])
				SCR_EntityHelper.DeleteEntityAndChildren(pieces[last]);
			pieces.Remove(last);
		}

		int topNode = nodeCount - 2;
		int bottomNode = nodeCount - 2;
		for (int piece = 0; piece < count; piece++)
		{
			float bottomDistance = endDistance - piece * pieceLength;
			float topDistance = bottomDistance - pieceLength;
			if (topDistance < 0)
			{
				topDistance = 0;
				if (!fitSpan)
					bottomDistance = pieceLength;
			}

			vector top = PositionAtArcLength(sim, nodeCount, topDistance, topNode);
			vector bottom = PositionAtArcLength(sim, nodeCount, bottomDistance, bottomNode);
			vector span = bottom - top;
			float spanLength = span.Length();

			vector direction;
			if (spanLength > 0.0001)
				direction = span * (1.0 / spanLength);
			else
				direction = ArcEvalDir(sim, m_aArcLength, nodeCount, topDistance);

			vector transform[4];
			BuildMatrix(direction, transform);
			transform[0] = transform[0] * m_fThicknessScale;
			if (fitSpan)
				transform[1] = transform[1] * ((spanLength + m_fSegmentOverlap) / Math.Max(0.01, authoredLength));
			transform[2] = transform[2] * m_fThicknessScale;
			transform[3] = top;
			if (fitSpan)
				transform[3] = top - direction * (m_fSegmentOverlap * 0.5);

			if (piece < pieces.Count())
			{
				if (pieces[piece])
					pieces[piece].SetTransform(transform);
				continue;
			}

			EntitySpawnParams spawnParams = new EntitySpawnParams();
			spawnParams.TransformMode = ETransformMode.WORLD;
			spawnParams.Transform = transform;
			IEntity pieceEntity = GetGame().SpawnEntityPrefab(pieceResource, GetGame().GetWorld(), spawnParams);
			if (!pieceEntity)
				continue;
			if (!m_CableMaterial.IsEmpty())
				SCR_Global.SetMaterial(pieceEntity, m_CableMaterial);

			// Pieces spawn in world space. Preserve that pose when parenting;
			// a stationary curve may never redraw to correct a doubled transform.
			if (owner)
				owner.AddChild(pieceEntity, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
			pieces.Insert(pieceEntity);
		}
		return true;
	}

	//! Interpolated rope position at a distance from the head, clamped to the rope. The node cursor
	//! keeps its place between calls, so distances that move steadily one way cost one walk over
	//! the nodes in total.
	protected vector PositionAtArcLength(PhysicsRopeSimulation sim, int nodeCount, float distance, inout int nodeCursor)
	{
		distance = Math.Clamp(distance, 0.0, m_aArcLength[nodeCount - 1]);
		while (nodeCursor > 0 && distance < m_aArcLength[nodeCursor])
			nodeCursor--;
		while (nodeCursor < nodeCount - 2 && distance > m_aArcLength[nodeCursor + 1])
			nodeCursor++;

		float spanStart = m_aArcLength[nodeCursor];
		float spanLength = m_aArcLength[nodeCursor + 1] - spanStart;
		float t = 0;
		if (spanLength > 0.0001)
			t = (distance - spanStart) / spanLength;

		vector from = sim.GetNodePosition(nodeCursor);
		vector to = sim.GetNodePosition(nodeCursor + 1);
		return from + (to - from) * t;
	}
}

[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Local-only PhysicsRope visual with a stable rest-length curve while pinned and normal simulation after release. Spawn without an RplComponent.")]
class PM_LocalRopeComponentClass : PhysicsRopeComponentClass
{
}

//! Local visual only; the mooring computes forces. Pinned nodes follow a rest-length curve;
//! releasing the tail resumes the base solver from that curve. Reset the base sync counter
//! before simulation to prevent its RPC on this unreplicated entity.
//! Distance culling and staggered frame updates limit rendering and loose-rope simulation.
//! A moving head follows its body; a missing head body hides the rope until its owner replaces it.
class PM_LocalRopeComponent : PhysicsRopeComponent
{
	//! Camera distance beyond which a pinned rope is a straight line between its ends, redrawn
	//! only once an end has moved STRAIGHT_REDRAW_METRES from where it was drawn.
	static const float STRAIGHT_LINE_DISTANCE = 200;
	static const float STRAIGHT_REDRAW_METRES = 1;
	//! Pinned endpoint movement allowed without redrawing.
	static const float STILL_METRES = 0.005;
	//! Longest step a loose rope simulates, so one updated every few frames stays stable.
	static const float MAX_LOOSE_STEP_SECONDS = 0.1;

	[Attribute("1", UIWidgets.CheckBox, "Render an intact mooring cable on a stable downward curve based on its rest length. ReleaseTail lets it fall normally.", category: "Shape")]
	protected bool m_bStraightWhilePinned;

	[Attribute("1", UIWidgets.EditBox, "Scale the cable mesh diameter without changing segment length or mooring physics. Applies to whole and filler pieces; end hardware keeps its authored size.", params: "0.01 inf", category: "Shape")]
	protected float m_fThicknessScale;

	[Attribute("0", UIWidgets.EditBox, "Maximum cable piece length in metres. Positive values fit the whole mesh to short spans along the curve, including the final partial span. Zero retains the authored whole and filler layout. Keep Mesh Length equal to the whole mesh's actual length; this changes visuals only.", params: "0 inf", category: "Shape")]
	protected float m_fVisualSegmentLength;

	[Attribute("0", UIWidgets.EditBox, "Spacing in metres used to create the curve and released-rope simulation nodes at maximum rope length, independently of the mesh length. The PhysicsRope dependency permits at most 63 nodes. Zero uses Mesh Length. More nodes give a smoother pinned curve and cost more after release; mooring forces are unchanged.", params: "0 inf", category: "Shape")]
	protected float m_fNodeSpacing;

	[Attribute("", UIWidgets.ResourcePickerThumbnail, "Short piece of the same cable that fills the length whole rope segments leave over at the head. Empty backs the last whole segment up over its neighbour instead.", "et", category: "Filler")]
	protected ResourceName m_sFillerPrefab;

	[Attribute("0.61", UIWidgets.EditBox, "Length in metres of the filler prefab's mesh.", params: "0 inf", category: "Filler")]
	protected float m_fFillerMeshLength;

	protected bool m_bHeadOnBody;
	protected ResourceName m_CableMaterial;
	protected PM_MooringAnchorComponent m_HeadMooring;
	protected PM_MooringAnchorComponent m_TailMooring;
	protected ref PM_TieOffWrap m_HeadWrap;
	protected ref PM_TieOffWrap m_TailWrap;

	void SetMooringEnds(PM_MooringAnchorComponent head, PM_MooringAnchorComponent tail)
	{
		// Deleted components clear weak references before their wrap objects are released.
		if (head == m_HeadMooring && tail == m_TailMooring && (head || !m_HeadWrap) && (tail || !m_TailWrap))
			return;
		m_HeadMooring = head;
		m_TailMooring = tail;
		m_HeadWrap = CreateTieOffWrap(head);
		m_TailWrap = CreateTieOffWrap(tail);
		m_bDrawn = false;
	}

	protected PM_TieOffWrap CreateTieOffWrap(PM_MooringAnchorComponent point)
	{
		if (!point || m_sRopePrefab.IsEmpty())
			return null;
		PM_TieOffWrapSettings settings = point.GetTieOffWrapSettings();
		if (!settings || !settings.m_bEnabled)
			return null;
		return new PM_TieOffWrap(point.GetOwner(), settings, m_sRopePrefab, m_fMeshLength, m_fThicknessScale, m_CableMaterial);
	}

	override void ReleaseTail()
	{
		SetMooringEnds(null, null);
		super.ReleaseTail();
	}

	override void OnDelete(IEntity owner)
	{
		SetMooringEnds(null, null);
		super.OnDelete(owner);
	}

	//! The mooring sets this before the first rendered frame, including after a reset.
	void SetCableMaterial(ResourceName material)
	{
		m_CableMaterial = material;
		PM_SinglePassRopeRenderer renderer = PM_SinglePassRopeRenderer.Cast(m_Renderer);
		if (renderer)
			renderer.SetCableMaterial(material);
	}

	protected bool m_bHidden;

	//! Frames this rope has spent within the draw distance. Each rope starts from a different
	//! count, so ropes that update every few frames take turns.
	protected int m_iFrame;
	protected static int s_iNextFirstFrame;

	protected bool m_bDrawn;
	protected bool m_bDrawnStraight;
	protected vector m_vDrawnAnchor;
	protected vector m_vDrawnTail;
	protected float m_fDrawnRestLength;
	protected bool m_bPresentationDriven;

	//! Frame time a loose rope has not simulated yet.
	protected float m_fUnsimulatedSeconds;

	override void OnPostInit(IEntity owner)
	{
		if (System.IsConsoleApp())
			return;

		super.OnPostInit(owner);

		if (m_fNodeSpacing > 0 && m_Sim)
		{
			int nodeCount = Math.Clamp(Math.Max(1, Math.Ceil(m_fRopeLength / Math.Max(0.01, m_fNodeSpacing))) + 1, 2, 63);
			int iterations = m_iSolverIterations;
			if (m_bIsProxy)
				iterations = 1;

			// Init only rebuilds the nodes before any frame has run. Simulation
			// settings and the collision callback installed by super stay attached.
			m_Sim.Init(owner.GetOrigin(), nodeCount, m_fRopeLength, iterations);
			if (!m_bIsProxy && m_fSpawnImpulseMagnitude > 0)
			{
				float angle = Math.RandomFloat(0, Math.PI2);
				float upFactor = Math.RandomFloat(-0.25, 0.25);
				vector impulseDirection = Vector(Math.Cos(angle), upFactor, Math.Sin(angle)).Normalized();
				m_Sim.AddImpulse(impulseDirection * m_fSpawnImpulseMagnitude);
			}
		}

		// The base renderer has drawn nothing yet, so swapping it leaves no segments behind.
		PM_SinglePassRopeRenderer renderer = new PM_SinglePassRopeRenderer();
		renderer.SetMeshLength(Math.Max(0.01, m_fMeshLength));
		renderer.SetThicknessScale(m_fThicknessScale);
		renderer.SetVisualSegmentLength(m_fVisualSegmentLength);
		renderer.SetFiller(m_sFillerPrefab, m_fFillerMeshLength);
		m_Renderer = renderer;
		m_iFrame = s_iNextFirstFrame;
		s_iNextFirstFrame++;
	}

	//! Frames between updates of a rope at this distance from the camera.
	static int FramesBetweenUpdates(float cameraDistance)
	{
		if (cameraDistance <= 10)
			return 1;
		if (cameraDistance <= 50)
			return 2;
		if (cameraDistance <= 100)
			return 4;
		return 8;
	}

	override void PinAnchorAtOffset(IEntity target, vector localOffset)
	{
		super.PinAnchorAtOffset(target, localOffset);
		m_bHeadOnBody = target != null;
	}

	override void ReleaseAnchorOverride()
	{
		super.ReleaseAnchorOverride();
		m_bHeadOnBody = false;
	}

	protected void SetHidden(IEntity owner, bool hidden)
	{
		if (hidden == m_bHidden)
			return;

		m_bHidden = hidden;
		if (hidden)
			owner.ClearFlags(EntityFlags.VISIBLE, true);
		else
			owner.SetFlags(EntityFlags.VISIBLE, true);
	}

	//! Moving anchor props supply their current endpoints after updating their pose.
	//! Draw in that same frame so component ordering cannot leave a gap at either end.
	void RefreshPinnedVisuals(vector anchor, vector tail, float restLength)
	{
		if (!m_Sim)
			return;
		SetLength(Math.Max(0.01, restLength), 0);
		if (!m_bStraightWhilePinned || !m_pTailTarget || !m_Renderer)
			return;

		m_bPresentationDriven = true;
		IEntity owner = GetOwner();
		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		float cameraDistance = Math3D.PointLineSegmentDistance(camera[3], anchor, tail);
		bool beyondDrawDistance = cameraDistance > PM_MooringComponent.DRAW_DISTANCE;
		SetHidden(owner, beyondDrawDistance);
		if (!beyondDrawDistance)
			DrawPinned(owner, anchor, tail, cameraDistance);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		vector anchor;
		if (m_pAnchorTarget)
			anchor = LocalToWorld(m_pAnchorTarget, m_vAnchorLocalOffset);
		else if (m_bHeadOnBody)
		{
			SetHidden(owner, true);
			return;
		}
		else
			anchor = LocalToWorld(owner, m_vAnchorLocalOffset);

		vector tail = anchor;
		if (m_pTailTarget)
			tail = LocalToWorld(m_pTailTarget, m_vTailLocalOffset);

		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		float cameraDistance = vector.Distance(camera[3], anchor);
		if (m_HeadWrap)
		{
			anchor = m_HeadWrap.ExitTowards(tail);
			m_HeadWrap.UpdateVisibility(camera[3]);
		}
		if (m_TailWrap)
		{
			tail = m_TailWrap.ExitTowards(anchor);
			m_TailWrap.UpdateVisibility(camera[3]);
		}
		if (m_pTailTarget)
			cameraDistance = Math3D.PointLineSegmentDistance(camera[3], anchor, tail);
		bool beyondDrawDistance = cameraDistance > PM_MooringComponent.DRAW_DISTANCE;
		SetHidden(owner, beyondDrawDistance);
		if (beyondDrawDistance)
			return;

		m_iFrame++;
		if (m_bStraightWhilePinned && m_pTailTarget && m_Sim && m_Renderer)
		{
			if (!m_bPresentationDriven)
				DrawPinned(owner, anchor, tail, cameraDistance);
#ifdef WORKBENCH
			if (m_bDebugVis)
				DrawDebugVis();
			else if (!m_aDebugShapes.IsEmpty())
				m_aDebugShapes.Clear();
#endif
			// Do not call the base frame: it would simulate and displace this curve.
			return;
		}

		StepLoose(owner, cameraDistance, timeSlice);
	}

	protected void DrawPinned(IEntity owner, vector anchor, vector tail, float cameraDistance)
	{
		int nodeCount = m_Sim.GetNodeCount();
		if (nodeCount < 2)
			return;

		bool straight = cameraDistance > STRAIGHT_LINE_DISTANCE;
		float restLength = m_Sim.GetRestLength();
		if (m_bDrawn && straight == m_bDrawnStraight && restLength == m_fDrawnRestLength)
		{
			float tolerance = STILL_METRES;
			if (straight)
				tolerance = STRAIGHT_REDRAW_METRES;
			else if (m_iFrame % FramesBetweenUpdates(cameraDistance) != 0)
				return;

			float toleranceSq = tolerance * tolerance;
			if (vector.DistanceSq(anchor, m_vDrawnAnchor) <= toleranceSq && vector.DistanceSq(tail, m_vDrawnTail) <= toleranceSq)
				return;
		}

		// SnapToStraightLine would overwrite the rope's rest length with the
		// current chord. SetNodePosition preserves that length while clearing
		// stored solver velocity, so waves only change the visible curve.
		vector sagDirection;
		float sag;
		if (!straight)
			sag = PM_MooringCableShape.SolveSagForSegments(tail, anchor, restLength, nodeCount - 1, sagDirection);
		for (int index = 0; index < nodeCount; index++)
		{
			float fromMouth = 1.0 - index / ((nodeCount - 1) * 1.0);
			m_Sim.SetNodePosition(index, PM_MooringCableShape.Sample(tail, anchor, sagDirection, sag, fromMouth));
		}
		if (m_sRopePrefab != ResourceName.Empty)
			m_Renderer.UpdateVisuals(m_Sim, m_sRopePrefab, owner, m_sRopeEndPrefab);

		m_bDrawn = true;
		m_bDrawnStraight = straight;
		m_vDrawnAnchor = anchor;
		m_vDrawnTail = tail;
		m_fDrawnRestLength = restLength;
	}

	//! Run the base solver on update frames. Its dt-squared gravity makes a single small
	//! movement an unsafe sleep criterion, especially immediately after release.
	protected void StepLoose(IEntity owner, float cameraDistance, float timeSlice)
	{
		m_fUnsimulatedSeconds += timeSlice;
		if (m_iFrame % FramesBetweenUpdates(cameraDistance) != 0)
			return;

		float step = Math.Min(m_fUnsimulatedSeconds, MAX_LOOSE_STEP_SECONDS);
		m_fUnsimulatedSeconds = 0;
		m_iSyncFrame = 0;
		super.EOnFrame(owner, step);
	}
}
