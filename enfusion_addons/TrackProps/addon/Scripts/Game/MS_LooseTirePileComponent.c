[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Releases the pile's tires for independent physics and removes them with the pile.")]
class MS_LooseTirePileComponentClass : ScriptComponentClass {}

class MS_LooseTirePileComponent : ScriptComponent
{
	protected ref array<IEntity> m_aTires;
	protected MS_TireBarricadePartComponent m_Support;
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

	void BindBoards(MS_TireBarricadeComponent barricade, IEntity front, IEntity back)
	{
		CaptureTires();
		IEntity pile = GetOwner();
		IEntity bottomTire;
		vector low = Vector(0, float.MAX, 0), high = Vector(0, -float.MAX, 0);
		foreach (IEntity tire : m_aTires)
		{
			if (!tire || !tire.GetPhysics())
				continue;
			vector centre = pile.CoordToLocal(tire.CoordToParent(tire.GetPhysics().GetCenterOfMass()));
			if (centre[1] < low[1])
			{
				low = centre;
				bottomTire = tire;
			}
			if (centre[1] > high[1])
				high = centre;
		}
		if (!bottomTire)
			return;

		vector bottom = pile.CoordToParent(low), top = pile.CoordToParent(high);
		m_vFrontLow = front.CoordToLocal(bottom);
		m_vFrontHigh = front.CoordToLocal(top);
		m_vBackLow = back.CoordToLocal(bottom);
		m_vBackHigh = back.CoordToLocal(top);
		float radius = 0.45 * pile.GetScale(); // Less than half the distance to the next stack.
		m_fRadiusSq = radius * radius;
		WatchSupport(barricade, bottomTire);
	}

	bool SupportsBoards(MS_TireBarricadeComponent barricade, vector front[4], vector back[4], array<IEntity> settleParts = null)
	{
		vector frontLow = m_vFrontLow.Multiply4(front), frontHigh = m_vFrontHigh.Multiply4(front);
		vector backLow = m_vBackLow.Multiply4(back), backHigh = m_vBackHigh.Multiply4(back);
		bool supported = m_Support && InPlace(m_Support.GetOwner(), frontLow, frontHigh, backLow, backHigh);
		if (supported && !settleParts)
			return true;
		foreach (IEntity tire : m_aTires)
		{
			if (!InPlace(tire, frontLow, frontHigh, backLow, backHigh))
				continue;
			if (!supported)
				supported = WatchSupport(barricade, tire);
			if (settleParts)
				settleParts.Insert(tire);
			else if (supported)
				return true;
		}
		return supported;
	}

	// One tire in the column supports the stack regardless of where the others go.
	protected bool WatchSupport(MS_TireBarricadeComponent barricade, IEntity tire)
	{
		MS_TireBarricadePartComponent support = MS_TireBarricadePartComponent.Find(tire);
		if (!support)
			return false;
		StopWatching();
		m_Support = support;
		support.Watch(barricade);
		return true;
	}

	bool IsSupportAwake()
	{
		return m_Support && m_Support.GetOwner().GetPhysics() && m_Support.GetOwner().GetPhysics().IsActive();
	}

	protected bool InPlace(IEntity tire, vector frontLow, vector frontHigh, vector backLow, vector backHigh)
	{
		if (!tire || tire.IsDeleted() || !tire.GetPhysics())
			return false;
		vector centre = tire.CoordToParent(tire.GetPhysics().GetCenterOfMass());
		return InColumn(centre, frontLow, frontHigh) && InColumn(centre, backLow, backHigh);
	}

	void StopWatching()
	{
		if (m_Support)
			m_Support.StopWatching();
		m_Support = null;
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
		foreach (IEntity tire : m_aTires)
		{
			// Parented tires simulate, but their entity transforms do not follow the bodies.
			if (tire && tire.GetParent() == owner)
				owner.RemoveChild(tire, true);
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
