[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Box where a carried MacGuffin is captured. Parent it to a vehicle or ship and it rides along.", color: "70 255 100 255")]
class MS_MacGuffinCaptureZoneEntityClass : GenericEntityClass {}

class MS_MacGuffinCaptureZoneEntity : GenericEntity
{
	static ref array<MS_MacGuffinCaptureZoneEntity> s_Zones = {};

	[Attribute("3 2 3", UIWidgets.Coords, "Half-width, half-height and half-length of the zone in this entity's local space.")]
	protected vector m_vHalfExtents;

	void MS_MacGuffinCaptureZoneEntity(IEntitySource src, IEntity parent)
	{
		s_Zones.Insert(this);
	}

	void ~MS_MacGuffinCaptureZoneEntity()
	{
		s_Zones.RemoveItem(this);
	}

	bool Contains(vector position)
	{
		vector local = CoordToLocal(position);
		return Math.AbsFloat(local[0]) <= m_vHalfExtents[0]
			&& Math.AbsFloat(local[1]) <= m_vHalfExtents[1]
			&& Math.AbsFloat(local[2]) <= m_vHalfExtents[2];
	}

#ifdef WORKBENCH
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		vector transform[4];
		GetWorldTransform(transform);
		Shape box = Shape.Create(ShapeType.BBOX, 0x4046FF64, ShapeFlags.ONCE | ShapeFlags.TRANSP | ShapeFlags.DOUBLESIDE, m_vHalfExtents * -1, m_vHalfExtents);
		box.SetMatrix(transform);
		super._WB_AfterWorldUpdate(timeSlice);
	}
#endif
}
