[ComponentEditorProps(category: "GameScripted/TastyWax/Flares", description: "Parent to an object and set its local position for the drop offset. The footprint stays horizontal; orange lines show its area and parent link.")]
class TW_AttachedFlareDropZoneComponentClass : TW_FlareDropZoneComponentClass {}

class TW_AttachedFlareDropZoneComponent : TW_FlareDropZoneComponent
{
	override protected bool PickDropPoint(out vector dropPoint)
	{
		string reason;
		if (!ReadFootprint(GetOwner(), reason))
			return false;
		return super.PickDropPoint(dropPoint);
	}

	override protected void GetFootprintTransform(IEntity owner, out vector transform[4])
	{
		// Inventory pivots and vehicle roll must not collapse the ground area.
		vector angles = owner.GetYawPitchRoll();
		Math3D.AnglesToMatrix(Vector(angles[0], 0, 0), transform);
		Math3D.MatrixScale(transform, owner.GetScale());
		transform[3] = owner.GetOrigin();
	}

	override protected float GetDropSurfaceY(vector point)
	{
		return SCR_TerrainHelper.GetTerrainY(point, GetOwner().GetWorld(), true);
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
		string reason;
		if (ReadFootprint(owner, reason))
		{
			// Native debug lines require a fixed-size buffer.
			vector outline[64];
			int count;
			for (int i = 0; i <= m_aFootprint.Count(); i++)
			{
				outline[count++] = m_aFootprint[i % m_aFootprint.Count()];
				if (count == 64 || i == m_aFootprint.Count())
				{
					Shape.CreateLines(Color.ORANGE, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER, outline, count);
					outline[0] = outline[count - 1];
					count = 1;
				}
			}
		}
		IEntity parent = owner.GetParent();
		if (!parent)
			return;
		Shape.CreateCross(Color.ORANGE, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER, parent.GetOrigin(), 2);
		Shape.CreateArrow(parent.GetOrigin(), owner.GetOrigin(), 1, Color.ORANGE, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
	}
#endif
}
