[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Releases the pile's tires for independent physics and removes them with the pile.")]
class MS_LooseTirePileComponentClass : ScriptComponentClass {}

class MS_LooseTirePileComponent : ScriptComponent
{
	protected ref array<IEntity> m_aTires;
	protected ref array<MS_TireBarricadePartComponent> m_aSupports;
	protected vector m_vFrontLow, m_vFrontHigh, m_vBackLow, m_vBackHigh;
	protected float m_fRadiusSq;
	protected bool m_bReleased;
	protected vector m_aPlaced[4];

	//! Moves a part that left the hierarchy as its old parent moved from one frame to the other.
	static void Carry(IEntity part, vector from[4], vector to[4])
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
	static void GetFrame(IEntity entity, out vector frame[4])
	{
		entity.GetWorldTransform(frame);
		for (int axis = 0; axis < 3; axis++)
			frame[axis] = frame[axis].Normalized();
	}

	protected void CaptureTires()
	{
		if (m_aTires)
			return;
		m_aTires = {};
		for (IEntity tire = GetOwner().GetChildren(); tire; tire = tire.GetSibling())
			m_aTires.Insert(tire);
	}

	protected float GroundOffset(IEntity owner)
	{
		IEntity bottom;
		foreach (IEntity tire : m_aTires)
		{
			if (tire && tire.GetPhysics() && (!bottom || tire.GetOrigin()[1] < bottom.GetOrigin()[1]))
				bottom = tire;
		}
		if (!bottom)
			return 0;

		Physics body = bottom.GetPhysics();
		int geom, count = body.GetNumGeoms();
		while (geom < count && body.GetGeomInteractionLayer(geom) != EPhysicsLayerPresets.Prop)
			geom++;
		if (geom == count)
			return 0;

		vector frame[4], mins, maxs;
		body.GetGeomWorldTransform(geom, frame);
		body.GetGeomDirectBounds(geom, mins, maxs);
		vector size = (maxs - mins) * bottom.GetScale();
		TraceCylinder trace = new TraceCylinder();
		trace.Radius = size[0] * 0.5;
		trace.Height = size[1];
		for (int axis = 0; axis < 3; axis++)
			trace.Mat[axis] = frame[axis].Normalized();
		trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		trace.LayerMask = EPhysicsLayerPresets.Prop;
		trace.Start = frame[3] + vector.Up * trace.Height;
		trace.End = frame[3] - vector.Up * trace.Height;
		float fraction = owner.GetWorld().TraceMove(trace, IsGround);
		float offset = (1 - 2 * fraction) * trace.Height;
		// A tire embedded past its centre can be pushed through the hill. Ignore blocked starts and large gaps.
		if (fraction == 0 || trace.TraceNorm[1] <= 0 || offset < -trace.Height * 0.5 || Math.AbsFloat(offset) < 0.001)
			return 0;
		return offset;
	}

	protected bool IsGround(notnull IEntity entity)
	{
		Physics body = entity.GetPhysics();
		return !body || (!body.IsDynamic() && !body.IsKinematic());
	}

	void BindBoards(MS_TireBarricadeComponent barricade, IEntity front, IEntity back)
	{
		CaptureTires();
		IEntity pile = GetOwner();
		m_aSupports = {};
		vector low = Vector(0, float.MAX, 0), high = Vector(0, -float.MAX, 0);
		foreach (IEntity tire : m_aTires)
		{
			if (!tire || !tire.GetPhysics())
				continue;
			MS_TireBarricadePartComponent part = MS_TireBarricadePartComponent.Find(tire);
			if (!part || !part.Watch(barricade))
			{
				StopWatching();
				return;
			}
			m_aSupports.Insert(part);
			vector centre = pile.CoordToLocal(tire.CoordToParent(tire.GetPhysics().GetCenterOfMass()));
			if (centre[1] < low[1])
				low = centre;
			if (centre[1] > high[1])
				high = centre;
		}
		if (m_aSupports.IsEmpty())
			return;

		vector bottom = pile.CoordToParent(low), top = pile.CoordToParent(high);
		m_vFrontLow = front.CoordToLocal(bottom);
		m_vFrontHigh = front.CoordToLocal(top);
		m_vBackLow = back.CoordToLocal(bottom);
		m_vBackHigh = back.CoordToLocal(top);
		float radius = 0.50 * pile.GetScale(); // Less than half the distance to the next stack.
		m_fRadiusSq = radius * radius;
	}

	bool SupportsBoards(vector front[4], vector back[4], notnull array<IEntity> awake, bool collectAllAwake)
	{
		if (!m_aSupports)
			return false;
		vector frontLow = m_vFrontLow.Multiply4(front), frontHigh = m_vFrontHigh.Multiply4(front);
		vector backLow = m_vBackLow.Multiply4(back), backHigh = m_vBackHigh.Multiply4(back);
		bool supported;
		bool needAwake = collectAllAwake || awake.IsEmpty();
		foreach (MS_TireBarricadePartComponent part : m_aSupports)
		{
			if (!part)
				continue;
			IEntity tire = part.GetOwner();
			Physics body = tire.GetPhysics();
			if (tire.IsDeleted() || !body || (supported && !body.IsActive()))
				continue;
			vector centre = tire.CoordToParent(body.GetCenterOfMass());
			if (!InColumn(centre, frontLow, frontHigh) || !InColumn(centre, backLow, backHigh))
				continue;
			if (!needAwake)
				return true;
			supported = true;
			if (body.IsActive())
			{
				awake.Insert(tire);
				if (!collectAllAwake)
					break;
			}
		}
		return supported;
	}

	void StopWatching()
	{
		if (!m_aSupports)
			return;
		foreach (MS_TireBarricadePartComponent part : m_aSupports)
		{
			if (part)
				part.StopWatching();
		}
		m_aSupports = null;
	}

	protected bool InColumn(vector centre, vector low, vector high)
	{
		if (low == high)
			return vector.DistanceSq(centre, low) <= m_fRadiusSq;
		return Math3D.PointLineSegmentDistanceSqr(centre, low, high) <= m_fRadiusSq;
	}

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner))
			return;

		// Wait until the complete prefab hierarchy has entered replication.
		GetGame().GetCallqueue().CallLater(ReleaseTires);
	}

	protected void ReleaseTires()
	{
		CaptureTires();
		IEntity owner = GetOwner();
		float offset;
		bool wake;
		if (!Replication.IsClient())
		{
			offset = GroundOffset(owner);
			IEntity parent = owner.GetParent();
			wake = offset != 0 || (parent && parent.FindComponent(MS_TireBarricadeComponent));
		}
		foreach (IEntity tire : m_aTires)
		{
			// Parented tires simulate, but their entity transforms do not follow the bodies.
			if (!tire || tire.GetParent() != owner)
				continue;
			owner.RemoveChild(tire, true);
			if (offset != 0)
				tire.SetOrigin(tire.GetOrigin() + vector.Up * offset);
			if (wake && tire.GetPhysics())
				tire.GetPhysics().SetActive(ActiveState.ACTIVE);
		}
		GetFrame(owner, m_aPlaced);
		m_bReleased = true;
	}

	//! Game Master moves a pile, or the barricade holding it, by resetting its transform on every machine.
	override protected void OnTransformResetImpl(TransformResetParams params)
	{
		super.OnTransformResetImpl(params);
		if (!m_bReleased || params.IsCorrection())
			return;

		IEntity owner = GetOwner();
		vector placed[4];
		GetFrame(owner, placed);
		foreach (IEntity tire : m_aTires)
		{
			if (tire && !tire.IsDeleted() && tire.GetParent() != owner)
				Carry(tire, m_aPlaced, placed);
		}
		Math3D.MatrixCopy(placed, m_aPlaced);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(ReleaseTires);

		if (Replication.IsClient() || !m_aTires)
			return;

		foreach (IEntity tire : m_aTires)
		{
			if (tire && !tire.IsDeleted() && tire.GetParent() != owner)
				RplComponent.DeleteRplEntity(tire, false);
		}
	}
}
