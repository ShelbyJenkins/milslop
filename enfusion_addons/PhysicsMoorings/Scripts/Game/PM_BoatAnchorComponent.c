[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Place as a child or slot prefab on a dynamic boat. Direct PM_MooringPoint children deploy from the hull; nested controls lower and weigh them. Inherits mooring force, break, reference and visual settings.")]
class PM_BoatAnchorComponentClass : PM_OperatedCableComponentClass {}

enum PM_EAnchorOperation
{
	IDLE,
	LOWERING,
	WEIGHING
}

//! One independently operated anchor, or a group of points sharing one control.
//! The assembly owns replicated state; the nearest dynamic ancestor receives the forces.
class PM_BoatAnchorComponent : PM_OperatedCableComponent
{
	[Attribute("anchor", UIWidgets.EditBox, "Anchor name shown in Lower/Weigh actions.", category: "Operation")]
	protected string m_sAnchorLabel;

	[Attribute("", UIWidgets.EditBox, "Boat-local identifier for actions on the boat's own manager. Leave empty when using only this assembly's nested Controls.", category: "Operation")]
	protected string m_sAnchorId;

	[Attribute("0", UIWidgets.CheckBox, "Start lowered, engaging after Settle Time. Otherwise the first Lower action deploys it.", category: "Operation")]
	protected bool m_bStartLowered;

	[Attribute("0", UIWidgets.CheckBox, "Only this boat's driver/pilot may use the controls, rechecked on the server at completion. Place the helm context or nested Controls within reach of that seat.", category: "Operation")]
	protected bool m_bDriverOnly;

	[Attribute("2", UIWidgets.EditBox, "Maximum horizontal boat speed when lowering, in m/s. Zero allows any speed. Weighing is always allowed.", params: "0 inf", category: "Operation")]
	protected float m_fMaxLowerSpeed;

	[Attribute("2", UIWidgets.EditBox, "Winch time after confirming Lower, in seconds. Then Settle Time precedes engagement. Zero skips the winch delay.", params: "0 inf", category: "Operation")]
	protected float m_fDeployTime;

	[Attribute("4", UIWidgets.EditBox, "Winch time after confirming Weigh, in seconds. The line holds until retrieval finishes. Zero stows immediately.", params: "0 inf", category: "Operation")]
	protected float m_fWeighTime;

	[Attribute("0", UIWidgets.CheckBox, "Let each deployment point's Anchor Presentation animate its local cable and optional anchor model while lowering and weighing. Physical engagement and retrieval timing are unchanged. Off retains the normal mooring cable renderer.", category: "Visuals")]
	protected bool m_bAnimateAnchorVisuals;

	[Attribute("1", UIWidgets.CheckBox, "Show this anchor's model at its cable exit while stowed. Off draws it only while lowering, deployed and weighing. Lives on the anchor, not on the deployment point, because a client resolves every point of one boat from the first point's authored data.", category: "Visuals")]
	protected bool m_bShowStowed;
	[Attribute("0 0 0", UIWidgets.Coords, "Stowed model offset from the cable exit in deployment-point local space, in metres.", params: "inf inf purpose=coords space=entity anglesVar=m_vStowedAngles", category: "Visuals")]
	protected vector m_vStowedOffset;
	[Attribute("0 0 0", UIWidgets.Coords, "Stowed model yaw, pitch and roll in degrees relative to the deployment point.", params: "inf inf purpose=angles space=entity coordsVar=m_vStowedOffset", category: "Visuals")]
	protected vector m_vStowedAngles;
	[Attribute("1", UIWidgets.EditBox, "Uniform scale of the anchor models at this assembly's points. Does not change the cable or physical restraint.", params: "0.01 inf", category: "Visuals")]
	protected float m_fAnchorModelScale;

	[Attribute("1", UIWidgets.EditBox, "Displayed anchor depth below still water, relative to the physical endpoint. 0.5 displays half the depth; 1 keeps the full depth. Animated cable length scales with its displayed span so compression adds no slack. Changes presentation only; requires Animate Anchor Visuals.", params: "0 1", category: "Visuals")]
	protected float m_fVisualDepthScale;
	//! Cosmetic reset timing is separate from the physical wire rows and reset solver.
	[RplProp()]
	protected ref array<WorldTimestamp> m_aVisualResetEndsAt = {};
	[RplProp()]
	protected ref array<float> m_aVisualResetFromLengths = {};
	//! Manual lowering previews are cosmetic bindings, independent of physical rows.
	[RplProp()]
	protected ref array<vector> m_aVisualManualAnchors = {};
	[RplProp()]
	protected ref array<RplId> m_aVisualManualBodyIds = {};
	[RplProp()]
	protected ref array<vector> m_aVisualManualInBody = {};
	[RplProp()]
	protected int m_iVisualManualMovingLines;
	[RplProp(onRplName: "OnAnchorOperationChanged")]
	protected int m_iVisualManualLines;
	protected ref array<IEntity> m_aVisualManualBodies = {};

	[Attribute("100", UIWidgets.EditBox, "Virtual mass per Auto Terrain anchor, in kilograms. Slides when horizontal cable pull exceeds Mass x 9.81 x Seabed Drag Multiplier. Zero fixes the endpoint; Manual cables and fasteners do not use this.", params: "0 inf", category: "Seabed Drag")]
	protected float m_fAnchorMass;

	[Attribute("10", UIWidgets.EditBox, "Horizontal resistance multiplier on virtual anchor weight. Larger values hold harder; zero removes resistance. Does not simulate seabed materials or chain links.", params: "0 inf", category: "Seabed Drag")]
	protected float m_fSeabedDragMultiplier;

	[Attribute("0.15", UIWidgets.EditBox, "Horizontal free movement of the hull fitting around a grounded Auto Terrain anchor, in metres. Zero starts pulling as soon as it moves sideways. Stiffness and Damping act horizontally beyond this radius; loaded extension and anchor dragging are additional movement. Auto Terrain anchors lower vertically, independent of point Anchor Angle or water depth. Manual cables and fasteners keep Cable Slack.", params: "0 inf", category: "Anchor geometry")]
	protected float m_fSurfaceSlack;

	[Attribute("0.0333333", UIWidgets.EditBox, "Response window for the first outward Auto Terrain catch, in seconds. Predicts a full contact-window load independently of the native tick phase; impulses and anchor movement still use the actual tick. Zero uses ordinary cable loading. Later pulls, Manual cables, fasteners and reset winching use the native timestep.", params: "0 inf", category: "Anchor geometry")]
	protected float m_fCatchResponseTime;

	[RplProp(onRplName: "OnAnchorOperationChanged")]
	protected PM_EAnchorOperation m_eOperation;
	[RplProp()]
	protected WorldTimestamp m_OperationEndsAt;
	protected IEntity m_OperationBody;
	[RplProp()]
	protected bool m_bGrounded;
	[RplProp()]
	protected float m_fGroundedSlack;

	bool IsGrounded() { return m_bGrounded; }

	//! The boat's contact system supplies grounding; the mooring add-on owns no hull geometry.
	void SetGrounded(bool grounded)
	{
		if (Replication.IsClient() || m_bGrounded == grounded) return;
		UpdateGroundedSlack();
		m_bGrounded = grounded;
		Replication.BumpMe();
	}

	//! Pay out while grounded so refloating cannot reconnect an overstretched spring.
	protected void UpdateGroundedSlack()
	{
		if (!m_bGrounded || !m_bAnchored || !m_DeploymentBody) return;
		float slack = m_fGroundedSlack;
		foreach (PM_MooringLineState state : m_aStates)
		{
			if (state.m_bSnapped || !UsesSurfaceRode(state)) continue;
			vector mouth = PM_GuidedPull.ModelPointInWorld(m_DeploymentBody, state.m_vMouth);
			slack = Math.Max(slack, GetCableForceSpan(state, state.m_vAnchor - mouth).Length() + Math.Max(0, m_fSurfaceSlack));
		}
		if (slack <= m_fGroundedSlack + 0.01) return;
		m_fGroundedSlack = slack;
		Replication.BumpMe();
	}

	override protected bool IsLineTemporarilySlack(PM_MooringLineState state)
	{
		return m_bGrounded && UsesSurfaceRode(state);
	}

	override protected float GetGroundAnchorMass(PM_MooringLineState state)
	{
		if (state.m_eAnchorMode != PM_EMooringAnchorMode.AUTO_TERRAIN || state.m_bDynamicAnchor || state.IsFastener() || state.m_bResetting)
			return 0;
		return Math.Max(0, m_fAnchorMass);
	}

	override protected float GetGroundAnchorHoldingForce(PM_MooringLineState state)
	{
		return GetGroundAnchorMass(state) * 9.81 * Math.Max(0, m_fSeabedDragMultiplier);
	}

	//! Operated terrain anchors use a planar rode approximation. This gives a
	//! predictable surface radius without making depth amplify cable slack.
	protected bool UsesSurfaceRode(PM_MooringLineState state)
	{
		return state.m_eAnchorMode == PM_EMooringAnchorMode.AUTO_TERRAIN && !state.m_bDynamicAnchor && !state.IsFastener() && !state.m_bResetting;
	}

	protected bool UsesCatchResponse(PM_MooringLineState state, float stretchingSpeed)
	{
		return UsesSurfaceRode(state) && !state.m_bHasPulled && stretchingSpeed > 0 && m_fCatchResponseTime > 0;
	}

	override protected float GetCableLoadStep(PM_MooringLineState state, float stretchingSpeed, float nativeDt)
	{
		if (UsesCatchResponse(state, stretchingSpeed))
			return m_fCatchResponseTime;
		return super.GetCableLoadStep(state, stretchingSpeed, nativeDt);
	}

	override protected float GetCableLoadExtension(PM_MooringLineState state, float loadedExtension, float stretchingSpeed, float nativeDt, float loadStep)
	{
		if (UsesCatchResponse(state, stretchingSpeed))
			// Remove only the current tick's contact overshoot; preserve a pre-existing gap.
			return Math.Max(0, loadedExtension - stretchingSpeed * nativeDt) + stretchingSpeed * loadStep;
		return super.GetCableLoadExtension(state, loadedExtension, stretchingSpeed, nativeDt, loadStep);
	}

	override protected vector GetCableForceSpan(PM_MooringLineState state, vector span)
	{
		if (UsesSurfaceRode(state))
			span[1] = 0;
		return span;
	}

	override protected vector GetCableForcePoint(Physics physics, PM_MooringLineState state, vector mouth)
	{
		if (!UsesSurfaceRode(state))
			return mouth;
		// The surface restraint retains the fitting's yaw lever without introducing
		// pitch/roll torque from a force that intentionally has no vertical component.
		vector transform[4];
		physics.GetDirectWorldTransform(transform);
		vector center = transform[3];
		mouth[1] = center[1];
		return mouth;
	}

	override protected float GetCableForceRestLength(PM_MooringLineState state, float physicalRestLength)
	{
		if (UsesSurfaceRode(state))
			return Math.Max(Math.Max(0, m_fSurfaceSlack), m_fGroundedSlack);
		return physicalRestLength;
	}

	override protected vector GetAutomaticAnchorDirection(PM_MooringLineState state, vector referenceWorld[4])
	{
		return Vector(0, -1, 0);
	}

	protected float SurfaceRodeCableLength(vector mouth, vector anchor)
	{
		float depth = mouth[1] - anchor[1];
		float radius = Math.Max(Math.Max(0, m_fSurfaceSlack), m_fGroundedSlack);
		return Math.Max(0.01, Math.Sqrt(depth * depth + radius * radius));
	}

	override protected float GetAssignedCableLength(PM_MooringLineState state, vector referenceMouth, vector anchor)
	{
		if (UsesSurfaceRode(state))
			return SurfaceRodeCableLength(referenceMouth, anchor);
		return super.GetAssignedCableLength(state, referenceMouth, anchor);
	}

	string GetAnchorLabel()
	{
		if (m_sAnchorLabel.IsEmpty())
			return "anchor";
		return m_sAnchorLabel;
	}

	//! Resolve a prefab-authored binding within this boat, including slotted assemblies.
	//! Scene entity names are not reliable identifiers on replicated prefab instances.
	static PM_BoatAnchorComponent FindOnBoat(IEntity boat, string anchorId, IEntity parent = null)
	{
		if (!boat || boat.IsDeleted() || anchorId.IsEmpty())
			return null;
		if (!parent)
			parent = boat;
		IEntity child = parent.GetChildren();
		while (child)
		{
			PM_BoatAnchorComponent anchor = PM_BoatAnchorComponent.Cast(child.FindComponent(PM_BoatAnchorComponent));
			if (anchor && anchor.m_sAnchorId == anchorId && anchor.GetMooringBody() == boat)
				return anchor;
			anchor = FindOnBoat(boat, anchorId, child);
			if (anchor)
				return anchor;
			child = child.GetSibling();
		}
		return null;
	}

	//! Enumerate anchors belonging to this body, excluding mooring lines and carried boats.
	static void GetOnBoat(IEntity boat, notnull array<PM_BoatAnchorComponent> anchors, IEntity parent = null)
	{
		if (!parent)
		{
			anchors.Clear();
			parent = boat;
		}
		if (!boat || boat.IsDeleted() || !parent)
			return;
		IEntity child = parent.GetChildren();
		while (child)
		{
			PM_BoatAnchorComponent anchor = PM_BoatAnchorComponent.Cast(child.FindComponent(PM_BoatAnchorComponent));
			if (anchor && anchor.GetMooringBody() == boat)
				anchors.Insert(anchor);
			GetOnBoat(boat, anchors, child);
			child = child.GetSibling();
		}
	}

	PM_EAnchorOperation GetOperation() { return m_eOperation; }
	override bool IsOperating() { return m_eOperation != PM_EAnchorOperation.IDLE; }
	bool UsesAnimatedAnchorVisuals() { return m_bAnimateAnchorVisuals; }
	bool ShowsStowedAnchor() { return m_bShowStowed; }
	vector GetStowedAnchorOffset() { return m_vStowedOffset; }
	vector GetStowedAnchorAngles() { return m_vStowedAngles; }
	float GetAnchorModelScale() { return m_fAnchorModelScale; }

#ifdef WORKBENCH
	//! Draw the stowed gizmos at the first point's cable exit, in that point's axes.
	override bool _WB_GetKeySpaceMatrixWorld(IEntity owner, BaseContainer src, string key, BaseContainerList ownerContainers, IEntity parent, out vector transformSpaceWorld[4])
	{
		if (key != "m_vStowedOffset" && key != "m_vStowedAngles")
			return false;

		for (IEntity child = owner.GetChildren(); child; child = child.GetSibling())
		{
			if (!child.FindComponent(PM_AnchorPresentationComponent))
				continue;

			vector world[4];
			child.GetWorldTransform(world);
			for (int row = 0; row < 4; row++)
				transformSpaceWorld[row] = world[row];

			transformSpaceWorld[3] = GetAnchorMouthWorld(child);
			return true;
		}

		return false;
	}
#endif
	bool IsAnchorVisualLowering() { return m_eOperation == PM_EAnchorOperation.LOWERING; }

	ResourceName GetAnchorRopePrefab()
	{
		InitializeSettings();
		return m_RopeAnchorPrefab;
	}

	ResourceName GetAnchorCableMaterial()
	{
		InitializeSettings();
		return m_CableMaterial;
	}

	float GetAnchorSnappedRopeLinger()
	{
		InitializeSettings();
		return Math.Max(0, m_fSnappedRopeLinger);
	}

	float GetOperationSecondsRemaining()
	{
		if (!IsOperating())
			return 0;
		ChimeraWorld world = GetGame().GetWorld();
		return Math.Max(0, m_OperationEndsAt.DiffSeconds(world.GetServerTimestamp()));
	}

	//! Server timestamps make an operation look the same after streaming or a late join.
	float GetAnchorVisualOperationProgress()
	{
		if (!IsOperating())
			return 0;
		float duration = m_fWeighTime;
		if (IsAnchorVisualLowering())
			duration = m_fDeployTime;
		if (duration <= 0)
			return 1;
		float progress = Math.Clamp(1 - GetOperationSecondsRemaining() / duration, 0, 1);
		return progress * progress * (3 - 2 * progress);
	}

	void OnAnchorOperationChanged()
	{
		ResumeVisuals(GetOwner());
	}

	//! Commands are server-authoritative; releasing the button after confirmation does not cancel.
	bool BeginOperation(bool lower)
	{
		if (Replication.IsClient() || !IsReady() || IsOperating())
			return false;
		string reason;
		if (lower && !CanLower(reason))
			return false;
		if (!lower && !m_bDeployed)
			return false;
		ClearManualAnchorVisualPreview();
		if (lower && m_bAnimateAnchorVisuals)
			CaptureManualAnchorVisualPreview();
		float duration = m_fWeighTime;
		m_eOperation = PM_EAnchorOperation.WEIGHING;
		if (lower)
		{
			duration = m_fDeployTime;
			m_eOperation = PM_EAnchorOperation.LOWERING;
		}
		m_OperationBody = GetMooringBody();
		ChimeraWorld world = GetGame().GetWorld();
		m_OperationEndsAt = world.GetServerTimestamp().PlusSeconds(Math.Max(0, duration));
		SetEventMask(GetOwner(), GetSimulationEventMask());
		ResumeVisuals(GetOwner());
		Replication.BumpMe();
		if (duration <= 0)
			FinishOperation();
		return true;
	}

	protected void FinishOperation()
	{
		PM_EAnchorOperation operation = m_eOperation;
		StopOperation(operation == PM_EAnchorOperation.LOWERING);
		if (operation == PM_EAnchorOperation.LOWERING)
		{
			if (!LowerAnchor())
			{
				ClearManualAnchorVisualPreview();
				Replication.BumpMe();
			}
		}
		else if (operation == PM_EAnchorOperation.WEIGHING)
			WeighAnchor();
	}

	protected void StopOperation(bool keepVisualPreview = false)
	{
		if (!keepVisualPreview)
			ClearManualAnchorVisualPreview();
		m_eOperation = PM_EAnchorOperation.IDLE;
		m_OperationBody = null;
		ResumeVisuals(GetOwner());
		Replication.BumpMe();
	}

	//! Presentation uses the same replicated endpoint as the cable. Missing/streamed-out points hide.
	bool GetAnchorVisualPosition(IEntity point, out vector position)
	{
		if (!m_bDeployed)
			return false;
		int line = FindLineIndexForPoint(point);
		if (line < 0 || IsLineSnapped(line))
			return false;
		for (int at = 0; at + ROPE_STRIDE <= m_aRopeLines.Count(); at += ROPE_STRIDE)
		{
			if (m_aRopeLines[at + 7] == line)
				return ResolveVisualAnchor(at / ROPE_STRIDE, position);
		}
		return false;
	}

	//! One cosmetic pose for the point's model and rope. Never changes physical rows,
	//! spring state, or deployment timing. A broken pose lets an existing rope release.
	bool GetAnchorVisualPose(IEntity point, out vector mouth, out vector endpoint, out float paidLength, out float deployedFraction, out bool broken)
	{
		mouth = vector.Zero;
		endpoint = vector.Zero;
		paidLength = 0;
		deployedFraction = 0;
		broken = false;
		IEntity body = GetMooringBody();
		if (!IsReady() || !body || body.IsDeleted() || !point || point.IsDeleted() || point.GetParent() != GetOwner())
			return false;
		PM_MooringPointComponent settings = PM_MooringPointComponent.Cast(point.FindComponent(PM_MooringPointComponent));
		if (!settings || settings.GetAnchorMode() == PM_EMooringAnchorMode.FASTENER)
			return false;
		InitializeSettings();
		vector bodyWorld[4], mouthInBody;
		if (!ResolveAnchorMouthInBody(point, body, mouthInBody))
			return false;
		body.GetWorldTransform(bodyWorld);
		mouth = PointInWorld(bodyWorld, mouthInBody);
		endpoint = mouth;
		int line = AnchorVisualLineIndex(point);
		broken = settings.IsDestroyed() && !settings.IsResetting();
		if (m_bDeployed && line >= 0 && IsLineSnapped(line))
			broken = true;
		if (!m_bDeployed && !IsAnchorVisualLowering())
			return true;
		deployedFraction = 1;
		if (IsAnchorVisualLowering())
			deployedFraction = GetAnchorVisualOperationProgress();
		else if (m_eOperation == PM_EAnchorOperation.WEIGHING)
			deployedFraction = 1 - GetAnchorVisualOperationProgress();
		vector physicalAnchor;
		float physicalLength;
		bool resolved;
		if (m_bDeployed)
		{
			for (int at = 0; at + ROPE_STRIDE <= m_aRopeLines.Count(); at += ROPE_STRIDE)
			{
				if (m_aRopeLines[at + 7] != line)
					continue;
				int row = at / ROPE_STRIDE;
				resolved = ResolveVisualAnchor(row, physicalAnchor);
				physicalLength = AnchorVisualPaidLength(row, line, settings);
				break;
			}
		}
		// Lowering has no physical row. The preview also covers its short
		// handoff/settle gap until the authoritative physical row arrives.
		if (!resolved && !broken)
		{
			if (settings.GetAnchorMode() == PM_EMooringAnchorMode.MANUAL)
			{
				resolved = ResolveManualAnchorVisualPreview(line, physicalAnchor);
				if (resolved)
					physicalLength = Math.Max(0.01, vector.Distance(mouth, physicalAnchor) + m_fSlack);
			}
			else
				resolved = PreviewAnchorVisual(body, settings, mouthInBody, physicalAnchor, physicalLength);
		}
		if (!resolved)
			return broken;
		bool surfaceVisual = settings.GetAnchorMode() == PM_EMooringAnchorMode.AUTO_TERRAIN && !settings.IsResetting() && !broken;
		float physicalSpan = vector.Distance(mouth, physicalAnchor);
		vector displayedAnchor = physicalAnchor;
		float waterLevel;
		EWaterSurfaceType surfaceType;
		if (QueryReferenceWaterLevel(body.GetWorld(), physicalAnchor, waterLevel, surfaceType) && physicalAnchor[1] < waterLevel)
			displayedAnchor[1] = waterLevel + (physicalAnchor[1] - waterLevel) * Math.Clamp(m_fVisualDepthScale, 0, 1);
		float displayedSpan = vector.Distance(mouth, displayedAnchor);
		endpoint = mouth + (displayedAnchor - mouth) * deployedFraction;
		// Keep the same horizontal free circle at compressed visual depth. Scaling
		// the physical payout would shrink its visible slack along with the depth.
		if (surfaceVisual)
			paidLength = SurfaceRodeCableLength(mouth, displayedAnchor) * deployedFraction;
		else if (physicalSpan > 0.0001)
			paidLength = Math.Max(0, physicalLength) * displayedSpan / physicalSpan * deployedFraction;
		return true;
	}

	//! Match CollectPoints ordering without constructing or mutating force states.
	protected int AnchorVisualLineIndex(IEntity point)
	{
		int line;
		IEntity child = GetOwner().GetChildren();
		while (child && line < MAX_LINES)
		{
			if (child.FindComponent(PM_MooringPointComponent))
			{
				while (line < MAX_LINES && IsPointDeleted(line))
					line++;
				if (line >= MAX_LINES)
					break;
				if (child == point)
					return line;
				line++;
			}
			child = child.GetSibling();
		}
		return -1;
	}

	protected void ClearManualAnchorVisualPreview()
	{
		m_aVisualManualAnchors.Clear();
		m_aVisualManualBodyIds.Clear();
		m_aVisualManualInBody.Clear();
		m_aVisualManualBodies.Clear();
		m_iVisualManualLines = 0;
		m_iVisualManualMovingLines = 0;
	}

	//! Only the server looks up a named marker. Peers use its captured world
	//! position or the same replicated moving-body binding, including late joins.
	protected void CaptureManualAnchorVisualPreview()
	{
		IEntity child = GetOwner().GetChildren();
		int line;
		while (child && line < MAX_LINES)
		{
			PM_MooringPointComponent point = PM_MooringPointComponent.Cast(child.FindComponent(PM_MooringPointComponent));
			if (point)
			{
				m_aVisualManualAnchors.Insert(vector.Zero);
				m_aVisualManualBodyIds.Insert(RplId.Invalid());
				m_aVisualManualInBody.Insert(vector.Zero);
				m_aVisualManualBodies.Insert(null);
				if (point.GetAnchorMode() == PM_EMooringAnchorMode.MANUAL)
				{
					IEntity marker = GetOwner().GetWorld().FindEntityByName(point.GetAnchorName());
					PM_MooringAnchorComponent binding;
					if (marker && !marker.IsDeleted())
						binding = PM_MooringAnchorComponent.Cast(marker.FindComponent(PM_MooringAnchorComponent));
					if (binding && binding.GetAnchorBody() != GetMooringBody())
					{
						m_aVisualManualAnchors[line] = marker.GetOrigin();
						m_iVisualManualLines |= 1 << line;
						IEntity anchorBody = binding.GetAnchorBody();
						if (anchorBody)
						{
							m_iVisualManualMovingLines |= 1 << line;
							m_aVisualManualBodies[line] = anchorBody;
							m_aVisualManualInBody[line] = binding.GetPositionInBody(anchorBody);
						}
					}
				}
				line++;
			}
			child = child.GetSibling();
		}
		RefreshManualAnchorVisualBindings();
	}

	//! Newly spawned marker bodies may obtain their RplId after the command.
	protected void RefreshManualAnchorVisualBindings()
	{
		bool changed;
		foreach (int line, IEntity body : m_aVisualManualBodies)
		{
			if (!body || body.IsDeleted() || m_aVisualManualBodyIds[line].IsValid())
				continue;
			RplComponent replication = RplComponent.Cast(body.FindComponent(RplComponent));
			if (replication && replication.Id().IsValid())
			{
				m_aVisualManualBodyIds[line] = replication.Id();
				changed = true;
			}
		}
		if (changed)
			Replication.BumpMe();
	}

	protected bool ResolveManualAnchorVisualPreview(int line, out vector anchor)
	{
		if (line < 0 || line >= m_aVisualManualAnchors.Count() || line >= m_aVisualManualBodyIds.Count() || line >= m_aVisualManualInBody.Count() || (m_iVisualManualLines & (1 << line)) == 0)
			return false;
		anchor = m_aVisualManualAnchors[line];
		if ((m_iVisualManualMovingLines & (1 << line)) == 0)
			return true;
		IEntity body;
		if (!Replication.IsClient() && line < m_aVisualManualBodies.Count())
			body = m_aVisualManualBodies[line];
		if (!body && m_aVisualManualBodyIds[line].IsValid())
		{
			RplComponent replication = RplComponent.Cast(Replication.FindItem(m_aVisualManualBodyIds[line]));
			if (replication)
				body = replication.GetEntity();
		}
		if (!body || body.IsDeleted())
			return false;
		anchor = body.CoordToParent(m_aVisualManualInBody[line]);
		return true;
	}

	protected float AnchorVisualPaidLength(int row, int line, PM_MooringPointComponent point)
	{
		float restLength = RopeDrawnLength(row);
		if (line < 0 || line >= m_aVisualResetEndsAt.Count() || line >= m_aVisualResetFromLengths.Count() || !point.IsResetting())
			return restLength;
		ChimeraWorld world = GetGame().GetWorld();
		float remaining = m_aVisualResetEndsAt[line].DiffSeconds(world.GetServerTimestamp());
		float progress = Math.Clamp(1 - remaining / Math.Max(0.1, point.GetPullTime()), 0, 1);
		float paidOut = 1 - progress * progress * (3 - 2 * progress);
		return restLength + Math.Max(0, m_aVisualResetFromLengths[line] - restLength) * paidOut;
	}

	//! A visual trace follows the current boat until physical engagement. It is
	//! deliberately independent of FixAnchors, water-reference capture and logging.
	protected bool PreviewAnchorVisual(IEntity body, PM_MooringPointComponent settings, vector mouthInBody, out vector anchor, out float length)
	{
		if (settings.GetAnchorMode() != PM_EMooringAnchorMode.AUTO_TERRAIN)
			return false;
		vector previewWorld[4];
		CaptureReferenceTransform(body, previewWorld);
		float waterLevel;
		EWaterSurfaceType surfaceType;
		if (m_bUseWaterLevelReference && QueryReferenceWaterLevel(body.GetWorld(), previewWorld[3], waterLevel, surfaceType)
			&& surfaceType == EWaterSurfaceType.WST_OCEAN)
		{
			vector origin = previewWorld[3];
			Math3D.AnglesToMatrix(Vector(Math3D.MatrixToAngles(previewWorld)[0], 0, 0), previewWorld);
			previewWorld[3] = Vector(origin[0], waterLevel + m_fReferenceHeightAboveWater, origin[2]);
		}
		vector direction = Vector(0, -1, 0);
		vector start = PointInWorld(previewWorld, mouthInBody);
		TraceParam trace = new TraceParam();
		trace.Start = start;
		trace.End = start + direction * Math.Max(0.01, settings.GetAnchorDistance());
		trace.Flags = TraceFlags.WORLD;
		trace.Exclude = body;
		trace.LayerMask = EPhysicsLayerPresets.Projectile;
		float fraction = body.GetWorld().TraceMove(trace, null);
		anchor = start + (trace.End - start) * fraction;
		length = SurfaceRodeCableLength(start, anchor);
		return true;
	}

	bool CanUserOperate(IEntity user)
	{
		if (!m_bDriverOnly)
			return true;
		ChimeraCharacter character = ChimeraCharacter.Cast(user);
		if (!character || character.IsDeleted())
			return false;
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		if (!access || access.IsGettingIn() || access.IsGettingOut() || CompartmentAccessComponent.GetVehicleIn(user) != GetMooringBody())
			return false;
		BaseCompartmentSlot slot = access.GetCompartment();
		return slot && slot.GetType() == ECompartmentType.PILOT && slot.GetOccupant() == user;
	}

	//! Shared by action availability and the authoritative commit. Never repairs a destroyed point.
	bool CanLower(out string reason, bool duringOperation = false)
	{
		reason = string.Empty;
		IEntity body = GetMooringBody();
		if (!m_bReady || !body)
			reason = "Anchor needs a parent boat";
		else if (IsBodyDestroyed(body))
			reason = "The boat is destroyed";
		else if (IsOperating() && !duringOperation)
			reason = "Anchor winch is already running";
		else if (m_bDeployed)
			reason = "Anchor is already lowered";
		else
		{
			Physics physics = body.GetPhysics();
			vector velocity = physics.GetVelocity();
			velocity[1] = 0;
			if (m_fMaxLowerSpeed > 0 && velocity.Length() > m_fMaxLowerSpeed)
				reason = "Slow the boat before lowering the anchor";
			else
			{
				bool found;
				IEntity child = GetOwner().GetChildren();
				while (child)
				{
					PM_MooringPointComponent point = PM_MooringPointComponent.Cast(child.FindComponent(PM_MooringPointComponent));
					if (point)
					{
						found = true;
						if (point.IsDestroyed() || point.IsResetting())
						{
							reason = "Repair and reset the anchor fitting first";
							return false;
						}
					}
					child = child.GetSibling();
				}
				if (!found)
					reason = "Anchor needs a deployment point";
			}
		}
		return reason.IsEmpty();
	}

	//! Server only. A new deployment measures fresh endpoints after validating the fitting.
	bool LowerAnchor()
	{
		string reason;
		if (Replication.IsClient() || !CanLower(reason))
			return false;
		DeployLines();
		Print(string.Format("PM_BoatAnchorComponent: %1 lowering %2 on %3", GetOwner().GetName(), m_sAnchorLabel, m_DeploymentBody.GetName()), LogLevel.NORMAL);
		return true;
	}

	bool WeighAnchor()
	{
		return ReleaseLines();
	}

	override protected bool ReleaseLines()
	{
		if (Replication.IsClient() || !m_bDeployed)
			return false;
		if (IsOperating())
			StopOperation();
		ClearManualAnchorVisualPreview();
		if (!super.ReleaseLines())
			return false;
		Print(string.Format("PM_BoatAnchorComponent: %1 weighed %2", GetOwner().GetName(), m_sAnchorLabel), LogLevel.NORMAL);
		return true;
	}

	override bool ResetLine(IEntity pointEntity)
	{
		bool reset = super.ResetLine(pointEntity);
		if (reset && m_bDeployed && m_bAnimateAnchorVisuals)
		{
			int line = AnchorVisualLineIndex(pointEntity);
			if (line >= 0 && line < m_aStates.Count())
			{
				m_aVisualResetEndsAt.Resize(m_aStates.Count());
				m_aVisualResetFromLengths.Resize(m_aStates.Count());
				ChimeraWorld world = GetGame().GetWorld();
				m_aVisualResetEndsAt[line] = world.GetServerTimestamp().PlusSeconds(Math.Max(0.1, m_aStates[line].m_Point.GetPullTime()));
				m_aVisualResetFromLengths[line] = m_aStates[line].m_fWinchFromLength;
				Replication.BumpMe();
			}
		}
		return reset;
	}

	//! Animated point presentation owns its rope; legacy dock rendering is unchanged.
	override protected bool UpdateRopes(IEntity owner)
	{
		if (!m_bAnimateAnchorVisuals)
			return super.UpdateRopes(owner);
		if (!m_aRopes.IsEmpty())
			ClearLocalRopes();
		return true;
	}

	override protected void ClearDeployment()
	{
		super.ClearDeployment();
		m_fGroundedSlack = 0;
		m_aVisualResetEndsAt.Clear();
		m_aVisualResetFromLengths.Clear();
	}

	override protected void OnReady()
	{
		if (m_bStartLowered)
			LowerAnchor();
	}

	override protected void UpdateOperation(IEntity body)
	{
		if (!IsOperating())
			return;
		if (IsAnchorVisualLowering() && m_bAnimateAnchorVisuals)
			RefreshManualAnchorVisualBindings();
		string reason;
		if (!body || body != m_OperationBody)
			StopOperation();
		else if (m_eOperation == PM_EAnchorOperation.LOWERING && !CanLower(reason, true))
			StopOperation();
		else if (GetOperationSecondsRemaining() <= 0)
			FinishOperation();
	}

	override protected void SimulateDeployment(IEntity body, float timeSlice)
	{
		UpdateGroundedSlack();
		super.SimulateDeployment(body, timeSlice);
	}
}
