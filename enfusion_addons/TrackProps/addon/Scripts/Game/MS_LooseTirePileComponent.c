[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Releases, moves and removes the physical parts of a tire stack.")]
class MS_LooseTirePileComponentClass : ScriptComponentClass {}

class MS_LooseTirePileComponent : ScriptComponent
{
	protected ref array<MS_TireBarricadePartComponent> m_aParts;
	protected vector m_aPlaced[4];
	protected IEntity m_Base;
	protected bool m_bParked, m_bPending, m_bReleased;

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner))
			return;
		GetGame().GetCallqueue().CallLater(Assemble);
	}

	protected void Collect(IEntity owner)
	{
		for (IEntity child = owner.GetChildren(); child; child = child.GetSibling())
		{
			MS_TireBarricadePartComponent part = MS_TireBarricadePartComponent.Cast(child.FindComponent(MS_TireBarricadePartComponent));
			if (part && child.GetPhysics())
			{
				m_aParts.Insert(part);
				// The foot, frame base or bottom tire sits at the prefab origin.
				if (owner == GetOwner() && (MS_TireBarricadeBaseComponent.Cast(part) || vector.DistanceSq(child.GetOrigin(), m_aPlaced[3]) < 0.0001))
					m_Base = child;
			}
			else if (child.GetChildren())
				Collect(child);
		}
	}

	protected void Assemble()
	{
		m_aParts = {};
		GetFrame(GetOwner(), m_aPlaced);
		Collect(GetOwner());
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			IEntity body = part.GetOwner();
			body.GetParent().RemoveChild(body, true);
		}

		if (m_Base && !Replication.IsClient())
		{
			foreach (MS_TireBarricadePartComponent part : m_aParts)
				part.Watch(this, m_Base);
		}
	}

	void OnSleep()
	{
		if (m_bPending || m_bParked || m_bReleased)
			return;
		m_bPending = true;
		GetGame().GetCallqueue().CallLater(Park, 0, false, false);
	}

	protected bool HasFixedSupport(bool recheck)
	{
		TraceParam trace = new TraceParam();
		trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		trace.Exclude = m_Base;
		trace.Start = m_Base.GetOrigin() + vector.Up * 0.05;
		trace.End = m_Base.GetOrigin() - vector.Up * 0.15;
		if (m_Base.GetWorld().TraceMove(trace, null) >= 1)
		{
			// A long base can bridge a dip under the centre ray.
			MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(this);
			if (frame && frame.FloorTouchesTerrain(trace.Start, trace.End))
				return true;

			// Deleting a moving platform does not wake the bodies it supported.
			if (recheck)
				m_Base.GetPhysics().SetActive(ActiveState.ACTIVE);
			return false;
		}
		if (!trace.TraceEnt)
			return true;
		Physics support = trace.TraceEnt.GetPhysics();
		if (!support || (!support.IsDynamic() && !support.IsKinematic() && !trace.TraceEnt.FindComponent(MS_TireBarricadePartComponent)))
			return true;

		m_bPending = true;
		GetGame().GetCallqueue().CallLater(Park, 250, false, true);
		return false;
	}

	protected bool CheckNeighbor(IEntity entity)
	{
		MS_TireBarricadePartComponent part = MS_TireBarricadePartComponent.Cast(entity.FindComponent(MS_TireBarricadePartComponent));
		return !part || m_aParts.Contains(part);
	}

	protected void Park(bool recheck)
	{
		m_bPending = false;
		if (m_bParked || m_bReleased)
			return;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (!part || !part.GetOwner() || !part.GetOwner().GetPhysics())
				return;
			if (part.GetOwner().GetParent())
				continue;
			if (part.GetOwner().GetPhysics().IsActive())
				return;
		}

		if (!m_Base || !m_Base.GetPhysics() || !HasFixedSupport(recheck))
			return;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (!part.GetOwner().GetParent() && part.HasEscaped(m_Base))
			{
				if (!MS_TireBarricadeComponent.Cast(this))
					m_bReleased = true;
				return;
			}
		}

		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(this);
		if (frame)
		{
			if (!frame.ReleaseJoints())
			{
				frame.Release(true);
				return;
			}
		}
		else
		{
			// Isolated stacks need normal collision response.
			vector mins, maxs, transform[4];
			m_Base.GetBounds(mins, maxs);
			m_Base.GetWorldTransform(transform);
			if (m_Base.GetWorld().QueryEntitiesByOBB(mins - "0.1 0.1 0.1", maxs + "0.1 0.1 0.1", transform, CheckNeighbor))
				return;
		}

		m_bParked = true;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (!part.GetOwner().GetParent())
				part.Park();
		}
	}

	void Resume()
	{
		if (!m_bParked)
			return;
		m_bParked = false;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (!part || !part.GetOwner() || part.GetOwner().GetParent())
				continue;
			Physics body = part.GetOwner().GetPhysics();
			if (body && body.GetSimulationState() == SimulationState.COLLISION)
				part.Resume();
		}
		MS_TireBarricadeComponent frame = MS_TireBarricadeComponent.Cast(this);
		if (frame)
			frame.FastenFrame();
	}

	protected void Carry(IEntity part, vector from[4], vector to[4])
	{
		vector transform[4], local[4];
		float scale = part.GetScale();
		GetFrame(part, transform);
		Math3D.MatrixInvMultiply4(from, transform, local);
		Math3D.MatrixMultiply4(to, local, transform);
		part.SetWorldTransform(transform);
		part.SetScale(scale);
		part.Update();
		GenericEntity moved = GenericEntity.Cast(part);
		if (moved)
			moved.OnTransformReset();

		// Clients receive the part's new place only from an awake body on the server.
		Physics physics = part.GetPhysics();
		if (physics && physics.IsDynamic() && !Replication.IsClient())
			physics.SetActive(ActiveState.ACTIVE);
	}

	//! The world transform without scale, so it can be inverted.
	protected void GetFrame(IEntity entity, out vector frame[4])
	{
		entity.GetWorldTransform(frame);
		for (int axis = 0; axis < 3; axis++)
			frame[axis] = frame[axis].Normalized();
	}

	// Game Master moves the root after its parts have left the hierarchy.
	override protected void OnTransformResetImpl(TransformResetParams params)
	{
		super.OnTransformResetImpl(params);
		if (!m_aParts || params.IsCorrection())
			return;

		Resume();
		vector placed[4];
		GetFrame(GetOwner(), placed);
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (part && part.GetOwner() && !part.GetOwner().IsDeleted() && !part.GetOwner().GetParent())
				Carry(part.GetOwner(), m_aPlaced, placed);
		}
		Math3D.MatrixCopy(placed, m_aPlaced);
	}

	override void OnDelete(IEntity owner)
	{
		m_bReleased = true;
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Assemble);
			if (m_bPending)
				GetGame().GetCallqueue().Remove(Park);
		}
		if (Replication.IsClient() || !m_aParts || owner.GetWorld().IsDestroying())
			return;
		foreach (MS_TireBarricadePartComponent part : m_aParts)
		{
			if (part && part.GetOwner() && !part.GetOwner().IsDeleted() && !part.GetOwner().GetParent())
				RplComponent.DeleteRplEntity(part.GetOwner(), false);
		}
	}
}
