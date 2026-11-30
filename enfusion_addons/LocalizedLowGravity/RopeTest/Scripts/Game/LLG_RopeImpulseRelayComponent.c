[ComponentEditorProps(category: "GameScripted/Localized Low Gravity", description: "Routes server-authorised rope-contact impulses to vehicle authority plus owner prediction, or a loose prop's single owner. No player-input override.")]
class LLG_RopeImpulseRelayComponentClass : ScriptComponentClass {}

class LLG_RopeImpulseRelayComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Opt-in multiplayer audit. Logs ownership transitions and matched impulse request/receive/apply IDs; does not change vehicle controls or transfer ownership."), RplProp(onRplName: "OnAuditChanged")]
	protected bool m_bLogNetwork;
	[RplProp()]
	protected string m_sAuditName;
	protected int m_RequestId;
	protected int m_Received;
	protected int m_Applied;
	protected int m_Dropped;
	protected int m_LastAppliedRequest;
	protected string m_LastPeer;
	protected bool m_LastOwnerHere;
	protected bool m_LastProxy;
	protected bool m_ReportedOwner;
	protected float m_AuditTime;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT);
		OnAuditChanged();
	}
	protected void OnAuditChanged()
	{
		if (m_bLogNetwork)
		{
			SetEventMask(GetOwner(), EntityEvent.FRAME);
			GetOwner().SetFlags(EntityFlags.ACTIVE);
		}
	}
	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || !m_bLogNetwork)
			return;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (rpl && !rpl.IsProxy())
		{
			m_sAuditName = owner.GetName();
			Replication.BumpMe();
		}
	}
	protected string AuditName()
	{
		if (!m_sAuditName.IsEmpty())
			return m_sAuditName;
		return GetOwner().GetName();
	}
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_bLogNetwork || SCR_Global.IsEditMode())
			return;
		m_AuditTime += timeSlice;
		if (m_AuditTime < 0.25)
			return;
		m_AuditTime = 0;
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!rpl)
			return;
		string peer = string.Format("%1", Replication.FindOwner(rpl.Id()));
		if (m_ReportedOwner && peer == m_LastPeer && rpl.IsOwner() == m_LastOwnerHere && rpl.IsProxy() == m_LastProxy)
			return;
		m_ReportedOwner = true;
		m_LastPeer = peer;
		m_LastOwnerHere = rpl.IsOwner();
		m_LastProxy = rpl.IsProxy();
		Physics physics = owner.GetPhysics();
		bool dynamicBody = physics && physics.IsDynamic();
		bool kinematicBody = physics && physics.IsKinematic();
		Print(string.Format("[LLG-ROPE-NET] OWNER body=%1 peer=%2 ownerHere=%3 proxy=%4 client=%5 dynamic=%6 kinematic=%7", AuditName(), peer, m_LastOwnerHere, m_LastProxy, Replication.IsClient(), dynamicBody, kinematicBody), LogLevel.NORMAL);
		Print(string.Format("[LLG-ROPE-NET] COUNTS body=%1 requests=%2 received=%3 applied=%4 dropped=%5", AuditName(), m_RequestId, m_Received, m_Applied, m_Dropped), LogLevel.NORMAL);
	}

	// Called only by the rope authority. Do not expose client-to-server force
	// requests: clients cannot choose which entity or force the server accepts.
	bool ApplyAuthoritativeImpulse(vector worldPoint, vector impulse)
	{
		IEntity owner = GetOwner();
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if ((rpl && rpl.IsProxy()) || (!rpl && Replication.IsClient()))
			return false;
		m_RequestId++;
		if (!rpl || rpl.IsOwner())
		{
			if (m_bLogNetwork && m_RequestId <= 32)
				Print(string.Format("[LLG-ROPE-NET] REQUEST body=%1 id=%2 route=local impulse=%3", AuditName(), m_RequestId, impulse), LogLevel.NORMAL);
			return ApplyHere(m_RequestId, owner.CoordToLocal(worldPoint), impulse);
		}
		// Native vehicles retain an authoritative physics simulation while a
		// client predicts them. Correct BOTH copies; owner-only impulses are
		// reconciled away. Loose replicated props still apply on one owner.
		if (LLG_PhysicsAuthority.CanSimulate(owner))
			ApplyHere(m_RequestId, owner.CoordToLocal(worldPoint), impulse);
		if (m_bLogNetwork && m_RequestId <= 32)
			Print(string.Format("[LLG-ROPE-NET] REQUEST body=%1 id=%2 route=owner-rpc impulse=%3", AuditName(), m_RequestId, impulse), LogLevel.NORMAL);
		Rpc(RpcDo_ApplyImpulse, m_RequestId, owner.CoordToLocal(worldPoint), impulse);
		return true;
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_ApplyImpulse(int requestId, vector localPoint, vector impulse)
	{
		m_Received++;
		if (m_bLogNetwork && m_Received <= 32)
			Print(string.Format("[LLG-ROPE-NET] RECEIVE body=%1 id=%2 client=%3 impulse=%4", AuditName(), requestId, Replication.IsClient(), impulse), LogLevel.NORMAL);
		ApplyHere(requestId, localPoint, impulse);
	}

	protected bool ApplyHere(int requestId, vector localPoint, vector impulse)
	{
		if (requestId <= m_LastAppliedRequest)
			return false;
		IEntity owner = GetOwner();
		// A message arriving after another ownership handoff must not push a
		// remote proxy. Attachment coordinates follow the moving body in transit.
		if (!LLG_PhysicsAuthority.CanSimulate(owner))
		{
			m_Dropped++;
			if (m_bLogNetwork && m_Dropped <= 16)
				Print(string.Format("[LLG-ROPE-NET] DROP body=%1 id=%2 reason=not-current-owner client=%3", AuditName(), requestId, Replication.IsClient()), LogLevel.WARNING);
			return false;
		}
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			m_Dropped++;
			if (m_bLogNetwork && m_Dropped <= 16)
				Print(string.Format("[LLG-ROPE-NET] DROP body=%1 id=%2 reason=no-dynamic-physics client=%3", AuditName(), requestId, Replication.IsClient()), LogLevel.WARNING);
			return false;
		}
		vector before = physics.GetVelocity();
		physics.SetActive(ActiveState.ACTIVE);
		physics.ApplyImpulseAt(owner.CoordToParent(localPoint), impulse);
		m_LastAppliedRequest = requestId;
		m_Applied++;
		if (m_bLogNetwork && m_Applied <= 32)
			Print(string.Format("[LLG-ROPE-NET] APPLY body=%1 id=%2 client=%3 before=%4 after=%5 applied=%6", AuditName(), requestId, Replication.IsClient(), before, physics.GetVelocity(), m_Applied), LogLevel.NORMAL);
		return true;
	}
}
