[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Fixed-anchor mooring. Configure length, strength and load breaking HERE. PhysicsRope Break Tension is deliberately disabled; it is not measured in Newtons.")]
class LLG_MooringComponentClass : ScriptComponentClass {}

class LLG_MooringComponent : ScriptComponent
{
	[Attribute("1", UIWidgets.CheckBox, category: "01 Attachment")]
	protected bool m_bEnabled;
	[Attribute("LLG_FloatingBoat", UIWidgets.EditBox, "Unique dynamic target name. May be empty if the attachment marker is parented to that body.", category: "01 Attachment")]
	protected string m_sTargetName;
	[Attribute("", UIWidgets.EditBox, "Optional named marker. Its initial world position becomes the hull-local attachment. Overrides Hull Offset.", category: "01 Attachment")]
	protected string m_sAttachmentName;
	[Attribute("-3 0 -8", UIWidgets.EditBox, "Fallback hull-local offset from centre of mass. Ignored when a marker is specified.", category: "01 Attachment")]
	protected vector m_vHullOffset;
	[Attribute("0", UIWidgets.EditBox, "Rest length, metres. Zero uses initial endpoint distance plus Slack. Positive values replace that automatic calculation.", category: "02 Restraint")]
	protected float m_fAuthoredLength;
	[Attribute("1", UIWidgets.EditBox, "Extra metres for automatic rest length. Ignored with an explicit length.", category: "02 Restraint")]
	protected float m_fSlack;
	[Attribute("6000", UIWidgets.EditBox, "Tension stiffness, N/m. Slack lines never push. This is an elastic tether, not an inextensible cable.", category: "02 Restraint")]
	protected float m_fStiffness;
	[Attribute("3000", UIWidgets.EditBox, "Axial damping, N s/m.", category: "02 Restraint")]
	protected float m_fDamping;
	[Attribute("1", UIWidgets.CheckBox, "OFF prevents overload release regardless of force. Endpoint deletion still removes the tether. PhysicsRope Break Tension is ignored.", category: "03 Load Breaking")]
	protected bool m_bLoadBreakingEnabled;
	[Attribute("18000", UIWidgets.EditBox, "Demanded load that breaks this mooring, Newtons. Zero or negative also disables load breaking. Configure HERE, not PhysicsRope Break Tension.", category: "03 Load Breaking")]
	protected float m_fBreakForce;
	[Attribute("0.05", UIWidgets.EditBox, "Continuous overload duration, simulated seconds.", category: "03 Load Breaking")]
	protected float m_fBreakDelay;
	[Attribute("0", UIWidgets.CheckBox, "Log demanded/applied force, extension, physics steps and ownership.", category: "04 Diagnostics")]
	protected bool m_bLogLoad;
	[Attribute("0", UIWidgets.CheckBox, "Bounded continuous rendered-COM motion audit on the always-ticking anchor, including remote ownership.", category: "04 Diagnostics")]
	protected bool m_bAuditMotion;
	[Attribute("0", UIWidgets.CheckBox, "Draw endpoint chord in Play: green=intact, red=released. This is not the rendered rope path.", category: "04 Diagnostics")]
	protected bool m_bDrawRuntimeChord;
	[Attribute("1", UIWidgets.CheckBox, "Selected editor preview: endpoint crosses and line. Red means unresolved attachment.", category: "05 Authoring")]
	protected bool m_bDrawEditorPreview;

	// Authority captures these once. JIP/new owners must not recapture a
	// stretched rope's current length as its new rest length.
	// Streamed vehicles are reconstructed from prefabs without their authored
	// scene names. Names select the target on authority; peers bind by RplId.
	[RplProp()]
	protected RplId m_TargetRplId = RplId.Invalid();
	[RplProp()]
	protected vector m_LocalAttachment;
	[RplProp()]
	protected float m_RestLength;
	[RplProp(onRplName: "OnStateChanged")]
	protected bool m_bReady;
	[RplProp(onRplName: "OnStateChanged")]
	protected bool m_bBroken;
	[RplProp()]
	protected string m_sReleaseReason;
	protected IEntity m_Target;
	protected PhysicsRopeComponent m_Rope;
	protected LLG_MooringBodyComponent m_BodyDriver;
	protected bool m_bVisualAttached;
	protected bool m_bVisualWarning;
	protected bool m_PreparedByBody;
	protected bool m_bWasPhysicsOwner;
	protected bool m_bReportedOwner;
	protected float m_ResolveTime;
	protected float m_WarningTime;
	protected float m_OverloadTime;
	protected float m_LogTime;
	protected float m_DemandedLoad;
	protected float m_AppliedLoad;
	protected float m_Extension;
	protected int m_PhysicsSteps;
	protected float m_ContactPathLength;
	protected vector m_ContactTailNeighbour;
	protected float m_ContactPathAge = 1;
	protected vector m_PreparedEndpoint;
	protected vector m_PreparedDirection;
	protected IEntity m_AuditedTarget;
	protected vector m_PreviousRenderedCenter;
	protected vector m_PreviousAuditVelocity;
	protected float m_PreviousAuditTime;
	protected float m_PeakMotionResidual;
	protected float m_PeakFrameMovement;
	protected int m_MotionCorrections;
	protected int m_MotionSamples;
	protected int m_MotionGaps;
	protected string m_AuditedPeer;
	protected bool m_AuditedLocalOwner;

	bool IsAuthority()
	{
		RplComponent rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (rpl)
			return !rpl.IsProxy();
		return !Replication.IsClient();
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME | EntityEvent.FIXEDFRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode())
			return;
		m_Rope = PhysicsRopeComponent.Cast(owner.FindComponent(PhysicsRopeComponent));
		// All OnPostInit calls have finished; disable the visual threshold
		// BEFORE PhysicsRope's first simulation frame.
		if (m_Rope)
			m_Rope.SetBreakTension(-1);
		ResolveAndInitialize(owner);
	}

	protected IEntity ResolveBody(IEntity owner, string targetName, string markerName)
	{
		IEntity body;
		if (!targetName.IsEmpty())
			body = owner.GetWorld().FindEntityByName(targetName);
		else if (!markerName.IsEmpty())
		{
			IEntity marker = owner.GetWorld().FindEntityByName(markerName);
			if (marker)
				body = marker.GetRootParent();
		}
		if (!body || body == owner || ChimeraCharacter.Cast(body))
			return null;
		IEntity parent = body.GetParent();
		while (parent)
		{
			if (ChimeraCharacter.Cast(parent))
				return null;
			parent = parent.GetParent();
		}
		return body;
	}

	protected bool ResolveAndInitialize(IEntity owner)
	{
		if (!m_bEnabled || !m_Rope || m_bBroken)
			return false;
		if (!m_Target)
		{
			if (IsAuthority())
				m_Target = ResolveBody(owner, m_sTargetName, m_sAttachmentName);
			else if (m_TargetRplId.IsValid())
			{
				RplComponent targetRpl = RplComponent.Cast(Replication.FindItem(m_TargetRplId));
				if (targetRpl)
					m_Target = targetRpl.GetEntity();
			}
		}
		if (!m_Target || !m_Target.GetPhysics())
			return false;
		if (!m_BodyDriver)
		{
			m_BodyDriver = LLG_MooringBodyComponent.Cast(m_Target.FindComponent(LLG_MooringBodyComponent));
			if (m_BodyDriver)
			{
				m_BodyDriver.Register(this);
			}
		}
		if (IsAuthority() && !m_bReady)
		{
			RplComponent targetRpl = RplComponent.Cast(m_Target.FindComponent(RplComponent));
			if (targetRpl)
			{
				m_TargetRplId = targetRpl.Id();
				if (!m_TargetRplId.IsValid())
					return false; // Wait for target registration before publishing ready.
			}
			Physics physics = m_Target.GetPhysics();
			if (!physics.IsDynamic() || physics.GetMass() <= 0)
				return false;
			Physics anchorPhysics = owner.GetPhysics();
			if (anchorPhysics && anchorPhysics.IsDynamic())
				return false;
			if (!m_sAttachmentName.IsEmpty())
			{
				IEntity marker = owner.GetWorld().FindEntityByName(m_sAttachmentName);
				if (!marker)
					return false;
				m_LocalAttachment = m_Target.CoordToLocal(marker.GetOrigin());
			}
			else
				m_LocalAttachment = physics.GetCenterOfMass() + m_vHullOffset;
			m_RestLength = m_fAuthoredLength;
			if (m_RestLength <= 0)
				m_RestLength = vector.Distance(owner.GetOrigin(), GetEndpoint()) + Math.Max(0, m_fSlack);
			m_RestLength = Math.Max(0.1, m_RestLength);
			m_bReady = true;
			Replication.BumpMe();
			Print(string.Format("[LLG-ROPE] %1 READY target=%2 length=%3 m attachment=%4 loadBreaking=%5 breakForce=%6 N. PhysicsRope Break Tension overridden to -1.", owner.GetName(), m_Target.GetName(), m_RestLength, m_LocalAttachment, LoadBreakingEnabled(), m_fBreakForce), LogLevel.NORMAL);
			if (!m_Target.FindComponent(NwkMovementComponent))
				Print(string.Format("[LLG-ROPE] %1: target lacks NwkMovementComponent; add NwkPhysicsMovementComponent to replicated loose props before multiplayer use.", owner.GetName()), LogLevel.WARNING);
		}
		OnStateChanged();
		return m_bReady;
	}

	protected void OnStateChanged()
	{
		if (!m_Rope || !IsAuthority())
			return; // PhysicsRope streams node positions to proxy renderers.
		if (m_bBroken)
		{
			m_Rope.ReleaseTail();
			return;
		}
		if (!m_bReady || !m_Target || m_bVisualAttached)
			return;
		m_Rope.SetBreakTension(-1);
		m_Rope.SetLength(m_RestLength, 0);
		m_Rope.PinTailAtOffset(m_Target, m_LocalAttachment);
		m_Rope.SnapToCatenary(GetOwner());
		m_bVisualAttached = true;
	}

	bool LoadBreakingEnabled() { return m_bLoadBreakingEnabled && m_fBreakForce > 0; }
	bool IsIntact() { return m_bEnabled && m_bReady && !m_bBroken && m_Target != null; }
	bool IsBroken() { return m_bBroken; }
	IEntity GetTarget() { return m_Target; }
	float GetRestLength() { return m_RestLength; }
	float GetDemandedLoad() { return m_DemandedLoad; }
	float GetAppliedLoad() { return m_AppliedLoad; }
	bool NeedsSimulation()
	{
		return IsIntact() && vector.Distance(GetEndpoint(), GetOwner().GetOrigin()) > m_RestLength + 0.001;
	}
	void SetContactPath(float length, vector tailNeighbour)
	{
		m_ContactPathLength = length;
		m_ContactTailNeighbour = tailNeighbour;
		m_ContactPathAge = 0;
	}
	vector GetEndpoint()
	{
		if (m_Target)
		{
			Physics physics = m_Target.GetPhysics();
			if (physics)
			{
				vector transform[4];
				physics.GetDirectWorldTransform(transform);
				// Authored marker coordinates are model-local; the direct physics
				// transform is COM-centred, not the model origin.
				vector offset = m_LocalAttachment - physics.GetCenterOfMass();
				return transform[3] + transform[0] * offset[0] + transform[1] * offset[1] + transform[2] * offset[2];
			}
			return m_Target.CoordToParent(m_LocalAttachment);
		}
		return GetOwner().GetOrigin();
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		// The target owner runs native physics callbacks; server-side overload
		// observation of a remote-owned target retains the fixed-frame path.
		if (m_BodyDriver && m_BodyDriver.IsEnabled() && LLG_PhysicsAuthority.CanSimulate(m_Target))
			return;
		SimulateMooring(timeSlice);
	}

	void SimulateMooring(float timeSlice, bool deferImpulse = false)
	{
		m_AppliedLoad = 0;
		m_DemandedLoad = 0;
		if (SCR_Global.IsEditMode() || !IsIntact() || timeSlice <= 0)
			return;
		IEntity owner = GetOwner();
		Physics physics = m_Target.GetPhysics();
		if (!physics || !physics.IsDynamic() || physics.GetMass() <= 0)
			return;
		m_PhysicsSteps++;
		bool physicsOwner = LLG_PhysicsAuthority.CanSimulate(m_Target);
		if (m_bLogLoad && (!m_bReportedOwner || physicsOwner != m_bWasPhysicsOwner))
		{
			Print(string.Format("[LLG-ROPE] %1 forceSimulationHere=%2 anchorAuthorityHere=%3 client=%4", owner.GetName(), physicsOwner, IsAuthority(), Replication.IsClient()), LogLevel.NORMAL);
			m_bReportedOwner = true;
			m_bWasPhysicsOwner = physicsOwner;
		}
		vector endpoint = GetEndpoint();
		vector displacement = endpoint - owner.GetOrigin();
		float distance = displacement.Length();
		if (m_ContactPathAge < 0.2 && m_ContactPathLength > distance)
		{
			// Opt-in contact experiment: bent path extension and tail direction
			// feed back into attachment load, not just the visual line.
			displacement = endpoint - m_ContactTailNeighbour;
			if (displacement.LengthSq() > 0.000001)
				displacement = displacement.Normalized() * m_ContactPathLength;
			distance = displacement.Length();
		}
		m_Extension = Math.Max(0, distance - m_RestLength);
		if (m_Extension <= 0 || distance <= 0.001)
		{
			m_OverloadTime = 0;
			return;
		}
		vector direction = displacement / distance;
		float speed = vector.Dot(physics.GetVelocityAt(endpoint), direction);
		float stiffness = Math.Max(0, m_fStiffness);
		float damping = Math.Max(0, m_fDamping);
		m_DemandedLoad = Math.Max(0, stiffness * m_Extension + damping * speed);
		// Anchor authority commits release. Native vehicles simulate forces on
		// authority and the predicting owner; loose props use one physics owner.
		if (IsAuthority())
		{
			if (LoadBreakingEnabled() && m_DemandedLoad > m_fBreakForce)
				m_OverloadTime += timeSlice;
			else
				m_OverloadTime = 0;
			if (LoadBreakingEnabled() && m_OverloadTime >= Math.Max(0.001, m_fBreakDelay))
			{
				ReleaseLine(string.Format("overload %1 N > %2 N for %3 s", m_DemandedLoad, m_fBreakForce, m_OverloadTime));
				return;
			}
		}
		if (!physicsOwner)
			return;
		// Implicit linear spring/damper update. Native ApplyImpulseAt handles
		// off-centre torque. No transform clamp, velocity reset or dropped dt.
		float denominator = 1 + (damping * timeSlice + stiffness * timeSlice * timeSlice) / physics.GetMass();
		m_AppliedLoad = Math.Max(0, (stiffness * (m_Extension + speed * timeSlice) + damping * speed) / denominator);
		m_PreparedEndpoint = endpoint;
		m_PreparedDirection = direction;
		m_PreparedByBody = deferImpulse;
		if (deferImpulse)
			return;
		// Unmodified bodies use the anchor callback; authored handlers share a
		// body-wide envelope instead of granting this allowance to every line.
		m_AppliedLoad = Math.Min(m_AppliedLoad, physics.GetMass() * 8);
		ApplyPreparedImpulse(timeSlice, 1);
	}
	void ApplyPreparedImpulse(float timeSlice, float scale)
	{
		LLG_MooringSimulationExtension simulationExtension;
		if (m_BodyDriver)
			simulationExtension = m_BodyDriver.GetSimulationExtension();
		if (simulationExtension && !simulationExtension.CanApplyImpulse(this))
		{
			m_AppliedLoad = 0;
			return;
		}
		if (!IsIntact() || !LLG_PhysicsAuthority.CanSimulate(m_Target) || timeSlice <= 0 || m_AppliedLoad <= 0)
			return;
		Physics physics = m_Target.GetPhysics();
		if (!physics || !physics.IsDynamic())
			return;
		m_AppliedLoad *= Math.Clamp(scale, 0, 1);
		physics.SetActive(ActiveState.ACTIVE);
		vector impulse = -m_PreparedDirection * m_AppliedLoad * timeSlice;
		vector beforeVelocity;
		if (simulationExtension)
			beforeVelocity = physics.GetVelocity();
		physics.ApplyImpulseAt(m_PreparedEndpoint, impulse);
		if (simulationExtension)
			simulationExtension.Submitted(m_Target, timeSlice, impulse, m_PreparedEndpoint, beforeVelocity, physics.GetVelocity(), m_PreparedByBody);
	}
	protected void AuditMotion()
	{
		if (!m_bAuditMotion || !m_Target || m_Target.IsDeleted())
			return;
		Physics physics = m_Target.GetPhysics();
		if (!physics)
			return;
		float now = GetOwner().GetWorld().GetWorldTime() * 0.001;
		float dt = now - m_PreviousAuditTime;
		vector center = m_Target.CoordToParent(physics.GetCenterOfMass());
		vector velocity = physics.GetVelocity();
		RplComponent targetRpl = RplComponent.Cast(m_Target.FindComponent(RplComponent));
		string peer = "unreplicated";
		bool localOwner = !Replication.IsClient();
		if (targetRpl && targetRpl.Id().IsValid())
		{
			peer = string.Format("%1", Replication.FindOwner(targetRpl.Id()));
			localOwner = targetRpl.IsOwner();
		}
		if (m_AuditedTarget != m_Target || peer != m_AuditedPeer || localOwner != m_AuditedLocalOwner)
		{
			PrintFormat("[LLG-ROPE-HANDOFF] %1 client=%2 peer=%3 ownerHere=%4 center=%5 velocity=%6 rest=%7 lastExtension=%8 lastApplied=%9", GetOwner().GetName(), Replication.IsClient(), peer, localOwner, center, velocity, m_RestLength, m_Extension, m_AppliedLoad);
			m_AuditedPeer = peer;
			m_AuditedLocalOwner = localOwner;
		}
		if (m_AuditedTarget == m_Target && dt > 0 && dt < 0.25)
		{
			vector movement = center - m_PreviousRenderedCenter;
			float residual = (movement - (velocity + m_PreviousAuditVelocity) * (0.5 * dt)).Length();
			m_PeakMotionResidual = Math.Max(m_PeakMotionResidual, residual);
			m_PeakFrameMovement = Math.Max(m_PeakFrameMovement, movement.Length());
			m_MotionSamples++;
			if (residual > 0.25 && m_MotionCorrections < 12)
			{
				m_MotionCorrections++;
				PrintFormat("[LLG-MOTION-CORRECTION] %1 client=%2 dt=%3 residual=%4 from=%5 to=%6 velocity=%7 canSimulate=%8", GetOwner().GetName(), Replication.IsClient(), dt, residual, m_PreviousRenderedCenter, center, velocity, LLG_PhysicsAuthority.CanSimulate(m_Target));
			}
		}
		else
			m_MotionGaps++;
		m_AuditedTarget = m_Target;
		m_PreviousAuditTime = now;
		m_PreviousRenderedCenter = center;
		m_PreviousAuditVelocity = velocity;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || !m_bEnabled)
			return;
		m_ResolveTime += timeSlice;
		m_ContactPathAge += timeSlice;
		m_WarningTime += timeSlice;
		if (!IsAuthority() && (!m_Target || m_Target.IsDeleted()))
		{
			// Streaming out is not rope breakage. Rebind the same replicated
			// target when it streams back in, retaining the authored rest state.
			if (m_BodyDriver)
				m_BodyDriver.Unregister(this);
			m_BodyDriver = null;
			m_Target = null;
		}
		if ((!m_Target || !m_bReady) && !m_bBroken && m_ResolveTime >= 0.5)
		{
			m_ResolveTime = 0;
			if (!ResolveAndInitialize(owner) && m_WarningTime >= 5)
			{
				Print(string.Format("[LLG-ROPE] %1 WAITING: target='%2' marker='%3'. Requires dynamic target, fixed anchor and PhysicsRope component.", owner.GetName(), m_sTargetName, m_sAttachmentName), LogLevel.WARNING);
				m_WarningTime = 0;
			}
		}
		if (IsAuthority() && m_bReady && !m_bBroken && (!m_Target || m_Target.IsDeleted()))
			ReleaseLine("target removed; not an overload break");
		if (IsAuthority() && m_Rope && m_Rope.IsBroken() && !m_bVisualWarning)
		{
			Print(string.Format("[LLG-ROPE] %1: visual solver stopped independently; restart Play after recompiling. Mooring intact=%2.", owner.GetName(), IsIntact()), LogLevel.WARNING);
			m_bVisualWarning = true;
		}
		m_LogTime += timeSlice;
		AuditMotion();
		if (m_bLogLoad && m_LogTime >= 5 && m_bReady)
		{
			Print(string.Format("[LLG-ROPE] %1 intact=%2 demand=%3 N applied=%4 N extension=%5 m steps=%6 endpoint=%7", owner.GetName(), IsIntact(), m_DemandedLoad, m_AppliedLoad, m_Extension, m_PhysicsSteps, GetEndpoint()), LogLevel.NORMAL);
			if (m_bAuditMotion)
				PrintFormat("[LLG-MOTION-SUMMARY] %1 client=%2 samples=%3 gaps=%4 peakResidual=%5 peakFrameMovement=%6", owner.GetName(), Replication.IsClient(), m_MotionSamples, m_MotionGaps, m_PeakMotionResidual, m_PeakFrameMovement);
			m_LogTime = 0;
		}
		if (m_bDrawRuntimeChord && !System.IsConsoleApp())
		{
			int color = Color.FromRGBA(70, 240, 130, 255).PackToInt();
			if (m_bBroken)
				color = Color.FromRGBA(255, 70, 70, 255).PackToInt();
			vector points[2] = {owner.GetOrigin(), GetEndpoint()};
			Shape.CreateLines(color, ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, points, 2);
		}
	}

	protected void ReleaseLine(string reason)
	{
		if (m_bBroken || !IsAuthority())
			return;
		m_bBroken = true;
		m_sReleaseReason = reason;
		Replication.BumpMe();
		OnStateChanged();
		Print(string.Format("[LLG-ROPE] RELEASED %1: %2", GetOwner().GetName(), reason), LogLevel.NORMAL);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_BodyDriver)
			m_BodyDriver.Unregister(this);
		super.OnDelete(owner);
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntity owner, IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(IEntity owner, float timeSlice)
	{
		if (!SCR_Global.IsEditMode())
			return;
		WorldEditorAPI api = GetOwner()._WB_GetEditorAPI();
		if (!api)
			return;
		IEntitySource entitySource = api.EntityToSource(owner);
		if (!entitySource || !api.IsEntitySelected(entitySource))
			return;
		BaseContainer source = GetComponentSource(owner);
		bool preview = m_bDrawEditorPreview;
		string targetName = m_sTargetName;
		string markerName = m_sAttachmentName;
		vector offset = m_vHullOffset;
		if (source)
		{
			source.Get("m_bDrawEditorPreview", preview);
			source.Get("m_sTargetName", targetName);
			source.Get("m_sAttachmentName", markerName);
			source.Get("m_vHullOffset", offset);
		}
		if (!preview)
			return;
		IEntity body = ResolveBody(owner, targetName, markerName);
		IEntity marker;
		if (!markerName.IsEmpty())
			marker = owner.GetWorld().FindEntityByName(markerName);
		bool valid = body && body.GetPhysics() && (markerName.IsEmpty() || marker);
		int color = Color.FromRGBA(255, 70, 70, 255).PackToInt();
		vector endpoint = owner.GetOrigin() + Vector(0, 2, 0);
		if (valid)
		{
			color = Color.FromRGBA(70, 210, 255, 255).PackToInt();
			if (marker)
				endpoint = marker.GetOrigin();
			else
				endpoint = body.CoordToParent(body.GetPhysics().GetCenterOfMass() + offset);
		}
		ShapeFlags flags = ShapeFlags.VISIBLE | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE;
		vector points[2] = {owner.GetOrigin(), endpoint};
		Shape.CreateLines(color, flags, points, 2);
		Shape.CreateCross(color, flags, owner.GetOrigin(), 0.5);
		Shape.CreateCross(color, flags, endpoint, 0.5);
	}
#endif
}
