[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Universal mooring point on a boat, dock or pier. Tie off finds a free nearby point on another body. Either end can untie. One moving end owns the shared cable; optional spawn pairing and Workbench snapping author an initial connection.")]
class PM_MooringAnchorComponentClass : PM_BoatMooringComponentClass {}

class PM_MooringAnchorComponent : PM_BoatMooringComponent
{
	[Attribute("", UIWidgets.Object, "Static tie-off on this fitting, using the connected cable's appearance. Shape picks the knot. Enable and fit it to hardware built into a boat model, or use the Cleat and PadEye prefab presets.", category: "Visuals")]
	protected ref PM_TieOffWrapSettings m_TieOffWrap;

	PM_TieOffWrapSettings GetTieOffWrapSettings() { return m_TieOffWrap; }

	[Attribute("", UIWidgets.EditBox, "Matching label for exactly two starting endpoints, for example Boat1_Back. Enter the same label on both points and enable Start Tied on either end. Required between moving bodies, including a boat carried in a ship's dock. Empty labels only auto-pair a moving body with a fixed point. Player Tie off remains manual and ignores this label.", category: "Mooring")]
	protected string m_sSpawnPair;

	[Attribute("0", UIWidgets.CheckBox, "Snap this point, or a vehicle carrying it, toward a nearby mooring point while dragging in Workbench. Keeps the vehicle's heading and the configured line length. Undo restores placement. Enable Start Tied separately to connect during play.", category: "Mooring authoring")]
	protected bool m_bSnapInWorkbench;

	[Attribute("1", UIWidgets.EditBox, "Maximum adjustment while snapping a point or vehicle in Workbench, in metres. Runtime uses Maximum Tie Distance.", params: "0.01 inf", category: "Mooring authoring")]
	protected float m_fWorkbenchSnapDistance;

	[RplProp()]
	protected RplId m_MateId = RplId.Invalid();
	[RplProp(onRplName: "OnCableMaterialChanged")]
	protected string m_sPairedCableMaterial;
	//! A permanent Manual line of another mooring ends here.
	[RplProp()]
	protected bool m_bHeldByManualLine;
	protected PM_MooringAnchorComponent m_Mate;
	protected float m_fPairRetry;
	protected float m_fStartTieElapsed;
	protected RplId m_StartMateId = RplId.Invalid();
	protected static ref array<PM_MooringAnchorComponent> s_Points = {};
	//! Start Tied gives up this many simulated seconds after it starts trying.
	static const float START_TIE_WINDOW = 30;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		s_Points.Insert(this);
	}

	IEntity GetAnchorBody()
	{
		return FindBoatBody(GetOwner());
	}

	//! Compose the hierarchy in body space; cached child poses may lag physics.
	vector GetPositionInBody(IEntity body)
	{
		vector transform[4];
		TransformInBody(GetOwner(), body, transform);
		return transform[3];
	}

	vector GetPosition()
	{
		IEntity body = GetAnchorBody();
		if (body)
			return PM_GuidedPull.ModelPointInWorld(body, GetPositionInBody(body));
		return GetOwner().GetOrigin();
	}

	PM_CableFittingComponent GetFitting()
	{
		for (IEntity child = GetOwner().GetChildren(); child; child = child.GetSibling())
		{
			PM_CableFittingComponent point = PM_CableFittingComponent.Cast(child.FindComponent(PM_CableFittingComponent));
			if (point)
				return point;
		}
		return null;
	}

	bool IsPaired() { return m_MateId.IsValid() || m_Mate != null; }

	//! A pair whose every line has snapped holds nothing, so a new tie may claim either end.
	bool IsHeld()
	{
		if (!IsPaired())
			return false;
		PM_MooringAnchorComponent controller = GetController();
		if (!controller || !controller.IsDeployed())
			return true;
		int line;
		for (IEntity child = controller.GetOwner().GetChildren(); child; child = child.GetSibling())
		{
			if (!child.FindComponent(PM_CableFittingComponent))
				continue;
			if (!controller.IsLineSnapped(line))
				return true;
			line++;
		}
		return false;
	}

	void SetHeldByManualLine(bool held)
	{
		if (Replication.IsClient() || held == m_bHeldByManualLine)
			return;
		m_bHeldByManualLine = held;
		Replication.BumpMe();
	}

	PM_MooringAnchorComponent GetMate()
	{
		if (!Replication.IsClient())
			return m_Mate;
		return PM_MooringAnchorComponent.Cast(Replication.FindItem(m_MateId));
	}

	PM_MooringAnchorComponent GetController()
	{
		if (IsDeployed())
			return this;
		return GetMate();
	}

	protected bool CanPairWith(PM_MooringAnchorComponent other, bool editor = false)
	{
		if (!other || other == this || !other.GetOwner() || other.GetOwner().IsDeleted() || other.GetOwner().GetWorld() != GetOwner().GetWorld())
			return false;
		IEntity body = GetAnchorBody();
		IEntity otherBody = other.GetAnchorBody();
		if ((!body && !otherBody) || (body && body == otherBody))
			return false;
		if (!GetFitting() || !other.GetFitting())
			return false;
		if (!editor)
		{
			if (IsHeld() || other.IsHeld() || m_bHeldByManualLine || other.m_bHeldByManualLine || HasBrokenLine() || other.HasBrokenLine() || IsBodyDestroyed(body) || IsBodyDestroyed(otherBody))
				return false;
			if ((body && !IsReady()) || (otherBody && !other.IsReady()))
				return false;
			vector velocity;
			if (body)
				velocity = body.GetPhysics().GetVelocity();
			if (otherBody)
				velocity -= otherBody.GetPhysics().GetVelocity();
			velocity[1] = 0;
			if ((m_fMaximumTieSpeed > 0 && velocity.Length() > m_fMaximumTieSpeed) || (other.m_fMaximumTieSpeed > 0 && velocity.Length() > other.m_fMaximumTieSpeed))
				return false;
		}
		return editor || vector.Distance(GetPosition(), other.GetPosition()) <= Math.Min(m_fMaximumTieDistance, other.m_fMaximumTieDistance);
	}

#ifdef WORKBENCH
	//! Property edits and undo can update sources without recreating the component.
	protected void ReadPlacementSettings()
	{
		BaseContainer source = GetComponentSource(GetOwner());
		source.Get("m_sSpawnPair", m_sSpawnPair);
		source.Get("m_bStartTied", m_bStartTied);
		source.Get("m_bSnapInWorkbench", m_bSnapInWorkbench);
		source.Get("m_fWorkbenchSnapDistance", m_fWorkbenchSnapDistance);
		source.Get("m_fMaximumTieDistance", m_fMaximumTieDistance);
		source.Get("m_fSlack", m_fSlack);
	}
#endif

	PM_MooringAnchorComponent FindMate(bool starting = false, bool editor = false)
	{
#ifdef WORKBENCH
		if (editor)
			ReadPlacementSettings();
#endif
		if (starting && !editor && m_StartMateId.IsValid())
		{
			PM_MooringAnchorComponent mate = PM_MooringAnchorComponent.Cast(Replication.FindItem(m_StartMateId));
			if (CanPairWith(mate))
				return mate;
			return null;
		}
		PM_MooringAnchorComponent nearest;
		float best = float.MAX;
		foreach (PM_MooringAnchorComponent candidate : s_Points)
		{
#ifdef WORKBENCH
			if (editor && candidate)
				candidate.ReadPlacementSettings();
#endif
			if (!CanPairWith(candidate, editor))
				continue;
			if (starting && m_sSpawnPair != candidate.m_sSpawnPair)
				continue;
			if (starting && m_sSpawnPair.IsEmpty() && GetAnchorBody() && candidate.GetAnchorBody())
				continue;
			float distance = vector.DistanceSq(GetPosition(), candidate.GetPosition());
			float range = Math.Min(m_fMaximumTieDistance, candidate.m_fMaximumTieDistance);
			if (distance > range * range)
				continue;
			if (distance < best)
			{
				nearest = candidate;
				best = distance;
			}
		}
		return nearest;
	}

	bool CanTie(out string reason)
	{
		reason = "";
		if (IsPaired() || m_bHeldByManualLine)
			reason = "This mooring point is already tied";
		else if (HasBrokenLine())
			reason = "Repair and reset the mooring fitting first";
		else if (!FindMate())
			reason = "Bring a free mooring point on another boat or dock within range and slow down";
		return reason.IsEmpty();
	}

	bool Tie(bool starting = false)
	{
		if (Replication.IsClient())
			return false;
		PM_MooringAnchorComponent mate = FindMate(starting);
		if (!mate)
			return false;
		ResourceName material = ResolvePairCableMaterial(mate, starting);
		// A static end delegates the single cable solve to its moving mate.
		if (!GetAnchorBody())
			return mate.StartPair(this, material);
		return StartPair(mate, material);
	}

	//! Server, for spawners: the free point on body nearest this one starts tied to it,
	//! retrying like Start Tied until both are ready. False when none is within tie range.
	bool StartTiedWith(IEntity body)
	{
		RplId id = Replication.FindItemId(this);
		if (Replication.IsClient() || !body || !id.IsValid())
			return false;
		PM_MooringAnchorComponent nearest;
		float best = float.MAX;
		foreach (PM_MooringAnchorComponent point : s_Points)
		{
			if (!point || point.GetAnchorBody() != body || point.IsPaired())
				continue;
			float distance = vector.DistanceSq(GetPosition(), point.GetPosition());
			if (distance < best)
			{
				nearest = point;
				best = distance;
			}
		}
		if (!nearest)
			return false;
		float range = Math.Min(m_fMaximumTieDistance, nearest.m_fMaximumTieDistance);
		if (best > range * range)
			return false;
		nearest.m_StartMateId = id;
		nearest.m_bStartTied = true;
		nearest.m_fPairRetry = 0;
		nearest.m_fStartTieElapsed = 0;
		nearest.SetEventMask(nearest.GetOwner(), nearest.GetSimulationEventMask());
		return true;
	}

	//! Explicit materials beat generic fittings; choose before delegating the solve.
	protected ResourceName ResolvePairCableMaterial(PM_MooringAnchorComponent mate, bool starting)
	{
		if (m_CableMaterial.IsEmpty())
			return mate.m_CableMaterial;
		if (mate.m_CableMaterial.IsEmpty() || m_CableMaterial == mate.m_CableMaterial || !starting)
			return m_CableMaterial;
		// Startup has no player initiator. Prefer the moving end, then compare stable IDs.
		if (!GetAnchorBody())
			return mate.m_CableMaterial;
		if (!mate.GetAnchorBody())
			return m_CableMaterial;
		string ownId = Replication.FindItemId(this).AsString();
		string mateId = Replication.FindItemId(mate).AsString();
		if (ownId.Compare(mateId) < 0)
			return m_CableMaterial;
		return mate.m_CableMaterial;
	}

	override protected ResourceName GetCableMaterial() { return m_sPairedCableMaterial; }

	//! The mate is paired already.
	override protected void ClaimFarPoint(PM_MooringAnchorComponent point, bool claim) {}

	override protected bool UpdateRopes(IEntity owner)
	{
		bool ready = super.UpdateRopes(owner);
		foreach (PM_MooringRope rope : m_aRopes)
		{
			PM_LocalRopeComponent localRope = PM_LocalRopeComponent.Cast(rope.m_Rope);
			if (localRope && !rope.m_bSnapped)
				localRope.SetMooringEnds(GetMate(), this);
		}
		return ready;
	}

	void OnCableMaterialChanged()
	{
		ClearLocalRopes();
		ResumeVisuals(GetOwner());
	}

	protected bool StartPair(PM_MooringAnchorComponent mate, ResourceName material)
	{
		if (!CanPairWith(mate) || !Replication.FindItemId(this).IsValid() || !Replication.FindItemId(mate).IsValid())
			return false;
		Untie();
		mate.Untie();
		SetMate(mate);
		mate.SetMate(this);
		if (!DeployMooring())
		{
			ClearPair();
			return false;
		}
		m_sPairedCableMaterial = material;
		Replication.BumpMe();
		m_bStartTied = false;
		mate.m_bStartTied = false;
		m_StartMateId = RplId.Invalid();
		return true;
	}

	bool Untie()
	{
		if (Replication.IsClient() || !IsPaired())
			return false;
		PM_MooringAnchorComponent controller = GetController();
		if (controller && controller.IsDeployed())
			return controller.ReleaseLines();
		ClearPair();
		return true;
	}

	protected void SetMate(PM_MooringAnchorComponent mate)
	{
		m_Mate = mate;
		m_MateId = RplId.Invalid();
		if (mate)
			m_MateId = Replication.FindItemId(mate);
		Replication.BumpMe();
	}

	protected void ClearPair()
	{
		PM_MooringAnchorComponent mate = m_Mate;
		SetMate(null);
		if (mate && mate.m_Mate == this)
			mate.SetMate(null);
	}

	override protected bool ReleaseLines()
	{
		if (!super.ReleaseLines())
			return false;
		ClearPair();
		return true;
	}

	override protected IEntity FindMooringTarget(PM_CableFittingComponent point)
	{
		PM_MooringAnchorComponent mate = GetMate();
		if (mate)
			return mate.GetOwner();
		return null;
	}

	override protected IEntity ResolveManualAnchor(IEntity owner, PM_MooringLineState state)
	{
		return FindMooringTarget(state.m_Point);
	}

	override protected vector GetTieVelocity(IEntity body)
	{
		vector velocity = body.GetPhysics().GetVelocity();
		PM_MooringAnchorComponent mate = GetMate();
		if (mate && mate.GetAnchorBody())
			velocity -= mate.GetAnchorBody().GetPhysics().GetVelocity();
		return velocity;
	}

	float PairLength(PM_MooringAnchorComponent mate)
	{
		float length = GetMooredLength();
		float slack = m_fSlack;
		if (mate && mate.GetFitting())
		{
			length = Math.Max(length, mate.GetMooredLength());
			slack = Math.Max(slack, mate.m_fSlack);
		}
		return Math.Max(0.01, length + slack);
	}

	override protected float GetTiedLength()
	{
		return PairLength(GetMate());
	}

	override void EOnFixedFrame(IEntity owner, float timeSlice)
	{
		if (GetAnchorBody())
			super.EOnFixedFrame(owner, timeSlice);
		else
		{
			SetStowedFittingReach();
			ClearEventMask(owner, GetSimulationEventMask() | EntityEvent.FRAME);
		}
		if (Replication.IsClient())
			return;
		if (IsDeployed())
		{
			if (!m_Mate || !m_Mate.GetOwner() || m_Mate.GetOwner().IsDeleted() || IsBodyDestroyed(m_Mate.GetAnchorBody()))
				ReleaseLines();
			else if (m_Mate.HasBrokenLine() && m_aStates.Count() > 0 && !IsLineSnapped(0))
				Snap(GetAnchorBody(), 0, "mate fitting damaged");
		}
		if (!m_bStartTied)
			return;
		m_fStartTieElapsed += timeSlice;
		if (m_fStartTieElapsed > START_TIE_WINDOW)
		{
			Print(string.Format("PM_MooringAnchorComponent: %1 at %2 found no free mooring point with Spawn Pair '%3' in range within %4 s; Start Tied gives up", owner.GetName(), owner.GetOrigin(), m_sSpawnPair, START_TIE_WINDOW), LogLevel.WARNING);
			m_bStartTied = false;
			m_StartMateId = RplId.Invalid();
			return;
		}
		m_fPairRetry -= timeSlice;
		if (m_fPairRetry <= 0)
		{
			m_fPairRetry = 0.5;
			Tie(true);
		}
		if (m_bStartTied)
			SetEventMask(owner, GetSimulationEventMask());
	}

	override void OnDelete(IEntity owner)
	{
		if (!SCR_Global.IsEditMode() && !Replication.IsClient())
			Untie();
		s_Points.RemoveItem(this);
		super.OnDelete(owner);
	}
}
