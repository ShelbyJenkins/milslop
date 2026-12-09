[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Wet dock: water that moves with this ship. A boat with its centre of mass in the box keeps its push but not the helm's hull drag, drift resistance, yaw relief, rudder or assisted handling, which take its speed over the ground for its speed through the water. Add one per dock to the ship root.")]
class CBM_WetDockComponentClass : CBM_RegionEditorComponentClass {}

class CBM_WetDockComponent : CBM_RegionEditorComponent
{
	[Attribute("0 0 0", UIWidgets.Coords, "Box centre in ship-local metres. Select Offset to preview the dock.", params: "inf inf 0 purpose=coords space=custom")]
	protected vector m_vOffset;

	[Attribute("5 2 20", UIWidgets.EditBox, "Half size in positive metres along the ship's X, Y and Z axes.")]
	protected vector m_vHalfExtents;

	protected static ref array<CBM_WetDockComponent> s_aDocks;

	//! Whether another ship's wet dock holds this world point.
	static bool Holds(vector worldPoint, IEntity boat)
	{
		if (!s_aDocks)
			return false;

		foreach (CBM_WetDockComponent dock : s_aDocks)
		{
			if (!dock || dock.GetOwner() == boat)
				continue;

			vector local = dock.GetOwner().CoordToLocal(worldPoint) - dock.m_vOffset;
			if (Math.AbsFloat(local[0]) <= dock.m_vHalfExtents[0] && Math.AbsFloat(local[1]) <= dock.m_vHalfExtents[1] && Math.AbsFloat(local[2]) <= dock.m_vHalfExtents[2])
				return true;
		}
		return false;
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;

		if (!s_aDocks)
			s_aDocks = {};
		s_aDocks.Insert(this);
	}

	override void OnDelete(IEntity owner)
	{
		if (s_aDocks)
			s_aDocks.RemoveItem(this);
		super.OnDelete(owner);
	}

#ifdef WORKBENCH
	override protected void DrawEditorPreview(IEntity owner)
	{
		vector transform[4];
		owner.GetWorldTransform(transform);
		transform[3] = owner.CoordToParent(m_vOffset);
		Shape box = Shape.Create(ShapeType.BBOX, Color.FromRGBA(60, 160, 255, 255).PackToInt(), ShapeFlags.VISIBLE | ShapeFlags.WIREFRAME | ShapeFlags.NOZBUFFER | ShapeFlags.ONCE, -m_vHalfExtents, m_vHalfExtents);
		box.SetMatrix(transform);
	}
#endif
}
