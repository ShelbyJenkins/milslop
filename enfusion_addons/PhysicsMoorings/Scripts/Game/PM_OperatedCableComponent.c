[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Shared cable deployment, fitting maintenance and owner prediction for operated anchors and moorings.")]
class PM_OperatedCableComponentClass : PM_MooringComponentClass {}

//! Shared cable lifecycle; concrete components own anchor and tie-off settings.
class PM_OperatedCableComponent : PM_MooringComponent
{
	[Attribute("1", UIWidgets.EditBox, "Seconds to hold a control before confirming deployment or release. Shared by both commands at every control station.", params: "0.1 inf", category: "Operation")]
	protected float m_fCommandHoldTime;

	[Attribute("0", UIWidgets.CheckBox, "Predict cable forces to fixed endpoints on the client currently simulating the body. Moving endpoints use server simulation. Deployment, damage and cable breaking remain server-authoritative; other clients draw the cable only.", category: "Simulation")]
	protected bool m_bPredictOnOwner;
	protected ref array<ref PM_MooringLineState> m_aPredictedStates = {};
	protected IEntity m_PredictionBody;
	protected int m_iPredictedDeploymentRevision = -1;

	[RplProp(onRplName: "OnDeploymentChanged")]
	protected bool m_bDeployed;
	[RplProp()]
	protected bool m_bReady;
	//! Rebuild visuals even if release and deployment both happened between two network updates.
	[RplProp(onRplName: "OnDeploymentChanged")]
	protected int m_iDeploymentRevision;
	protected IEntity m_DeploymentBody;

	// Model-free entities have no rigid body to deliver SIMULATE. The fixed world tick
	// advances the same spring solver, with its supplied fixed time step.
	override protected int GetSimulationEventMask()
	{
		return EntityEvent.FIXEDFRAME;
	}

	override protected IEntity GetMooringBody()
	{
		return FindBoatBody(GetOwner().GetParent());
	}

	static IEntity FindBoatBody(IEntity body)
	{
		while (body && !body.IsDeleted())
		{
			Physics physics = body.GetPhysics();
			if (physics && physics.IsDynamic() && physics.GetMass() > 0)
				return body;
			body = body.GetParent();
		}
		return null;
	}

	//! Pure fitting geometry for runtime and prefab-editor presentation, even without an assembly.
	static vector GetAnchorMouthWorld(IEntity point)
	{
		if (!point || point.IsDeleted())
			return vector.Zero;
		IEntity body = FindBoatBody(point.GetParent());
		if (!body)
		{
			body = point;
			while (body.GetParent() && !body.GetParent().IsDeleted())
				body = body.GetParent();
		}
		vector mouthInBody;
		if (!ResolveAnchorMouthInBody(point, body, mouthInBody))
			return point.GetOrigin();
		vector bodyWorld[4];
		body.GetWorldTransform(bodyWorld);
		return mouthInBody.Multiply4(bodyWorld);
	}

	protected static bool ResolveAnchorMouthInBody(IEntity point, IEntity body, out vector mouthInBody)
	{
		mouthInBody = vector.Zero;
		if (!point || point.IsDeleted() || !body || body.IsDeleted())
			return false;
		PM_CableFittingComponent settings = PM_CableFittingComponent.Cast(point.FindComponent(PM_CableFittingComponent));
		if (!settings)
			return false;
		vector pointInBody[4];
		TransformInBody(point, body, pointInBody);
		LeadAndMouthOfPoint(point, body, settings, pointInBody, mouthInBody);
		return true;
	}

	bool IsDeployed() { return m_bDeployed; }

	//! Presentation: snap bits and fitting health replicate; local solver states do not.
	//! A released broken assembly stays unavailable until its fitting is reset.
	bool HasBrokenLine()
	{
		if (m_iSnappedLines != 0)
			return true;
		for (IEntity child = GetOwner().GetChildren(); child; child = child.GetSibling())
		{
			PM_CableFittingComponent point = PM_CableFittingComponent.Cast(child.FindComponent(PM_CableFittingComponent));
			if (point && (point.IsDestroyed() || point.IsResetting()))
				return true;
		}
		return false;
	}

	float GetCommandHoldTime() { return Math.Max(0.1, m_fCommandHoldTime); }

	bool IsReady()
	{
		return m_bReady && GetMooringBody() != null;
	}

	protected void SetStowedFittingReach()
	{
		for (IEntity child = GetOwner().GetChildren(); child; child = child.GetSibling())
		{
			PM_CableFittingComponent point = PM_CableFittingComponent.Cast(child.FindComponent(PM_CableFittingComponent));
			if (point)
				point.SetWithinSnapDistance(true);
		}
	}

	protected void ClearLocalRopes()
	{
		foreach (PM_MooringRope rope : m_aRopes)
			DeleteRope(rope);
		m_aRopes.Clear();
		m_bRopesSpawned = false;
	}

	//! Pins belong to the boat, which may outlive a deleted or detached assembly.
	override protected void DestroyPin(PM_MooringLineState state)
	{
		PhysicsJoint pin = state.m_Pin;
		state.m_Pin = null;
		if (pin && m_DeploymentBody && m_DeploymentBody.GetPhysics() && PinAnchorExists(state))
			pin.Destroy();
	}

	void OnDeploymentChanged()
	{
		ClearLocalRopes();
		ClearAnchorInterpolation();
		ClearOwnerPrediction();
		// Re-read attachment transforms for the new deployment, including a rotated slot.
		m_bPointsRead = false;
		ResumeVisuals(GetOwner());
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;
		owner.SetFlags(EntityFlags.ACTIVE);
		// Slot ancestry may not be installed until after init. Resolve it on the first physics step.
		if (!Replication.IsClient() || m_bPredictOnOwner)
			SetEventMask(owner, GetSimulationEventMask());
		ResumeVisuals(owner);
	}

	protected void ClearOwnerPrediction()
	{
		m_aPredictedStates.Clear();
		m_PredictionBody = null;
		m_iPredictedDeploymentRevision = -1;
	}

	protected void PredictOnBoatOwner(float timeSlice)
	{
		IEntity body = GetMooringBody();
		RplComponent replication;
		if (body)
			replication = RplComponent.Cast(body.FindComponent(RplComponent));
		if (!m_bPredictOnOwner || !m_bReady || !m_bDeployed || !replication || !replication.IsOwnerProxy() || IsBodyDestroyed(body))
		{
			ClearOwnerPrediction();
			return;
		}
		if (body != m_PredictionBody || m_iDeploymentRevision != m_iPredictedDeploymentRevision)
		{
			ClearOwnerPrediction();
			m_PredictionBody = body;
			m_iPredictedDeploymentRevision = m_iDeploymentRevision;
		}
		PredictFixedGroundAnchorForces(body, timeSlice, m_aPredictedStates);
	}

	protected bool IsBodyDestroyed(IEntity body)
	{
		if (!body) return false;
		DamageManagerComponent damage = DamageManagerComponent.Cast(body.FindComponent(DamageManagerComponent));
		return damage && damage.GetState() == EDamageState.DESTROYED;
	}

	//! Entity poses can lag the current native body under way. Measuring an anchor
	//! from that old pose would preload the new cable before it has caught anything.
	override protected void CaptureReferenceTransform(IEntity owner, vector transform[4])
	{
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			super.CaptureReferenceTransform(owner, transform);
			return;
		}
		physics.GetDirectWorldTransform(transform);
		// The direct origin is at COM; reference points are authored in model space.
		transform[3] = PointInWorld(transform, -physics.GetCenterOfMass());
	}

	override protected bool FixAnchors(IEntity owner, Physics physics)
	{
		// Refresh the water datum for each deployment without moving the body.
		m_bHasWaterReference = false;
		CaptureWaterReference(owner, false);
		return super.FixAnchors(owner, physics);
	}

	override protected void RecordRopeLines(IEntity owner)
	{
		super.RecordRopeLines(owner);
		if (m_bRopeDataRecorded)
		{
			m_iDeploymentRevision++;
			Replication.BumpMe();
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		IEntity body = GetMooringBody();
		if (!m_bDeployed || !body)
		{
			FlushSnapEffects();
			ClearLocalRopes();
			if (!body || !IsOperating())
				ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}
		super.EOnFrame(body, timeSlice);
	}

	//! Only the authority clears replicated endpoint arrays. Clients rebuild from the new snapshot.
	protected void ClearDeployment()
	{
		ClearLocalRopes();
		foreach (PM_MooringLineState state : m_aStates)
		{
			DestroyPin(state);
			if (state.m_bResetting)
				EndReset(state, false);
		}
		m_aStates.Clear();
		m_aPoints.Clear();
		m_aRopeLines.Clear();
		m_aRopeAnchorBodyIds.Clear();
		m_aRopeAnchorInBody.Clear();
		m_aRopeMovingAnchors.Clear();
		ClearAnchorInterpolation();
		m_fNextAnchorSnapshot = 0;
		m_bPointsRead = false;
		m_bHasFittings = false;
		m_bAnchored = false;
		m_bMoored = false;
		m_bPlaced = false;
		m_bHasWaterReference = false;
		m_bRopeDataRecorded = false;
		m_bWarnedManualAnchor = false;
		m_iSnappedLines = 0;
		m_iDamageSnaps = 0;
		m_fSimulatedTime = 0;
		m_fLogTime = 0;
		m_fNextAnchorAttempt = 0;
		m_fNextSnapDistanceCheck = 0;
		m_DeploymentBody = null;
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (Replication.IsClient())
		{
			PredictOnBoatOwner(timeSlice);
			return;
		}
		IEntity body = GetMooringBody();
		UpdateOperation(body);
		if (!body)
		{
			if (m_bDeployed)
				ReleaseLines();
			return;
		}
		if (!m_bReady)
		{
			m_bReady = true;
			SetStowedFittingReach();
			Replication.BumpMe();
			OnReady();
		}
		if (!m_bDeployed)
		{
			if (!IsOperating())
				ClearEventMask(owner, GetSimulationEventMask());
			return;
		}
		if (body != m_DeploymentBody)
		{
			ReleaseLines();
			return;
		}
		SimulateDeployment(body, timeSlice);
		// A retrieval timer must finish even after the solver sleeps on broken lines.
		if (IsOperating())
			SetEventMask(owner, GetSimulationEventMask());
	}

	//! Detached fittings reset in place; deployed fittings use the cable reset winch.
	override bool ResetLine(IEntity pointEntity)
	{
		if (m_bDeployed)
			return super.ResetLine(pointEntity);
		if (Replication.IsClient() || !pointEntity || pointEntity.GetParent() != GetOwner())
			return false;
		PM_CableFittingComponent point = PM_CableFittingComponent.Cast(pointEntity.FindComponent(PM_CableFittingComponent));
		if (!point || !point.IsResettable() || !point.IsDestroyed() || !point.IsResetting())
			return false;
		point.FinishReset(true);
		return true;
	}

	//! Called by the authority after the concrete anchor or mooring validates its command.
	protected void DeployLines()
	{
		ClearDeployment();
		m_DeploymentBody = GetMooringBody();
		m_DamageManager = DamageManagerComponent.Cast(m_DeploymentBody.FindComponent(DamageManagerComponent));
		m_bDeployed = true;
		m_iDeploymentRevision++;
		Replication.BumpMe();
		SetEventMask(GetOwner(), GetSimulationEventMask());
		ResumeVisuals(GetOwner());
	}

	//! Deliberate release causes no snap, fitting damage or lingering broken rope.
	protected bool ReleaseLines()
	{
		if (Replication.IsClient() || !m_bDeployed)
			return false;
		m_bDeployed = false;
		ClearDeployment();
		SetStowedFittingReach();
		m_iDeploymentRevision++;
		Replication.BumpMe();
		ClearEventMask(GetOwner(), GetSimulationEventMask() | EntityEvent.FRAME);
		return true;
	}

	bool IsOperating() { return false; }

	protected void OnReady() {}

	protected void UpdateOperation(IEntity body) {}

	protected void SimulateDeployment(IEntity body, float timeSlice)
	{
		super.EOnSimulate(body, timeSlice);
	}
}
