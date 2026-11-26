[ComponentEditorProps(category: "GameScripted/TastyWax/Flares", description: "Drops randomly colored mortar flares at random points inside the closed polygon that owns it.")]
class TW_FlareDropZoneComponentClass : ScriptComponentClass {}

class TW_FlareDropZoneComponent : ScriptComponent
{
	protected static const int GROUND_POINT_ATTEMPTS = 64;
	protected static const float FULL_HUE_CIRCLE_DEGREES = 360;
	protected static const float MIN_NEARBY_WEIGHT = 0.05;

	[Attribute("1", UIWidgets.Slider, "HSV saturation shared by every flare. Zero is white, one is the fully saturated hue.", "0 1 0.01", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fSaturation;

	[Attribute("1", UIWidgets.Slider, "HSV value shared by every flare. Zero is black, one is full brightness.", "0 1 0.01", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fValue;

	[Attribute("3", UIWidgets.EditBox, "Most flares alive at once. A flare counts from its drop until its native burn ends, including the one-second launch delay.", "1 100 1", category: "Tasty Wax/Flare Drop Zone")]
	protected int m_iMaxFlaresAtOnce;

	// Keep these serialized field names so existing placed zones retain their values.
	[Attribute("50", UIWidgets.EditBox, "Lowest deployment offset in metres above the terrain at the drop point.", "1 1000 1", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fMinHeight;

	[Attribute("100", UIWidgets.EditBox, "Highest deployment offset in metres above the terrain at the drop point.", "1 1000 1", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fMaxHeight;

	[Attribute("100", UIWidgets.EditBox, "Spacing radius in metres. New drops prefer points far from active flares within this distance; zero disables the bias.", "0 1000 1", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fSpacingRadius;

	[Attribute("4", UIWidgets.EditBox, "Shortest wait in seconds between drop attempts.", "0.1 3600 0.1", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fMinDropInterval;

	[Attribute("12", UIWidgets.EditBox, "Longest wait in seconds between drop attempts. An attempt made while the zone is full drops nothing.", "0.1 3600 0.1", category: "Tasty Wax/Flare Drop Zone")]
	protected float m_fMaxDropInterval;

	[Attribute("0", UIWidgets.CheckBox, "Log each successful drop's position, deployment height, color, and live flare count.", category: "Tasty Wax/Flare Drop Zone")]
	protected bool m_bLogDropDetails;

	protected ref array<vector> m_aFootprint = {};
	protected vector m_vFootprintMin;
	protected vector m_vFootprintMax;
	protected ref array<TW_MortarFlareDropComponent> m_aDrops = {};
	protected int m_iDropCount;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || !GetGame() || Replication.IsClient())
			return;

		string reason;
		if (m_iMaxFlaresAtOnce < 1)
			reason = "max_flares_not_positive";
		else if (m_fMinHeight <= 0 || m_fMaxHeight < m_fMinHeight)
			reason = "height_range_invalid";
		else if (m_fSpacingRadius < 0)
			reason = "spacing_radius_negative";
		else if (m_fMinDropInterval <= 0 || m_fMaxDropInterval < m_fMinDropInterval)
			reason = "drop_interval_invalid";
		else
			ReadFootprint(owner, reason);

		if (!reason.IsEmpty())
		{
			PrintFormat("TW_FLARE_DROP_ZONE event=rejected zone=%1 origin=%2 reason=%3", owner.GetName(), owner.GetOrigin(), reason, level: LogLevel.ERROR);
			return;
		}

		PrintFormat("TW_FLARE_DROP_ZONE event=initialized zone=%1 origin=%2 points=%3 maxFlares=%4 heightOffset=%5 spacingRadius=%6 interval=%7 saturation=%8 value=%9",
			owner.GetName(), owner.GetOrigin(), m_aFootprint.Count(), m_iMaxFlaresAtOnce,
			string.Format("%1..%2", m_fMinHeight, m_fMaxHeight), m_fSpacingRadius,
			string.Format("%1..%2", m_fMinDropInterval, m_fMaxDropInterval),
			m_fSaturation, m_fValue, level: LogLevel.DEBUG);
		ScheduleNextDrop();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(DropFlare);
		foreach (TW_MortarFlareDropComponent drop : m_aDrops)
		{
			if (!drop)
				continue;
			IEntity dropEntity = drop.GetOwner();
			if (dropEntity && !dropEntity.IsDeleted())
				RplComponent.DeleteRplEntity(dropEntity, false);
		}
		m_aDrops.Clear();
		super.OnDelete(owner);
	}

	protected void GetFootprintTransform(IEntity owner, out vector transform[4])
	{
		owner.GetTransform(transform);
	}

	protected bool ReadFootprint(IEntity owner, out string reason)
	{
		PolylineShapeEntity shape = PolylineShapeEntity.Cast(owner);
		if (!shape)
		{
			reason = "owner_not_polyline_shape";
			return false;
		}
		if (!shape.IsClosed())
		{
			reason = "outline_not_closed";
			return false;
		}

		array<vector> localPoints = {};
		shape.GetPointsPositions(localPoints);
		int count = localPoints.Count();
		// Ignore the engine's optional repeated closing anchor.
		if (count > 3 && vector.Distance(localPoints[0], localPoints[count - 1]) <= 0.001)
			count--;
		if (count < 3)
		{
			reason = "fewer_than_three_points";
			return false;
		}

		vector transform[4];
		GetFootprintTransform(owner, transform);
		float minX, minZ, maxX, maxZ;
		m_aFootprint.Clear();
		for (int i = 0; i < count; i++)
		{
			vector point = localPoints[i].Multiply4(transform);
			if (i == 0 || point[0] < minX) minX = point[0];
			if (i == 0 || point[0] > maxX) maxX = point[0];
			if (i == 0 || point[2] < minZ) minZ = point[2];
			if (i == 0 || point[2] > maxZ) maxZ = point[2];
			m_aFootprint.Insert(point);
		}
		if (maxX - minX <= 0.001 || maxZ - minZ <= 0.001)
		{
			reason = "outline_has_no_area";
			return false;
		}
		m_vFootprintMin = Vector(minX, 0, minZ);
		m_vFootprintMax = Vector(maxX, 0, maxZ);
		return true;
	}

	protected void ScheduleNextDrop()
	{
		float delay = Math.RandomFloatInclusive(m_fMinDropInterval, m_fMaxDropInterval);
		GetGame().GetCallqueue().CallLater(DropFlare, delay * 1000, false);
	}

	protected void DropFlare()
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted())
			return;

		int alive = CountLiveFlares();
		if (alive >= m_iMaxFlaresAtOnce)
		{
			PrintFormat("TW_FLARE_DROP_ZONE event=full zone=%1 alive=%2 max=%3", owner.GetName(), alive, m_iMaxFlaresAtOnce, level: LogLevel.DEBUG);
			ScheduleNextDrop();
			return;
		}

		vector dropPoint;
		if (!PickDropPoint(dropPoint))
		{
			PrintFormat("TW_FLARE_DROP_ZONE event=drop_skipped zone=%1 reason=no_point_inside_outline attempts=%2", owner.GetName(), GROUND_POINT_ATTEMPTS, level: LogLevel.WARNING);
			ScheduleNextDrop();
			return;
		}

		// Deployment height is relative to the surface, regardless of authored Y.
		float terrainY = GetDropSurfaceY(dropPoint);
		dropPoint[1] = terrainY;
		float heightOffset = Math.RandomFloatInclusive(m_fMinHeight, m_fMaxHeight);
		float hue = Math.RandomFloat(0, FULL_HUE_CIRCLE_DEGREES);
		int red, green, blue;
		TW_RainbowColor.GetRgb255ForHue(hue, m_fSaturation, m_fValue, red, green, blue);
		TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Drop(dropPoint, red, green, blue, heightOffset);
		if (!drop)
		{
			PrintFormat("TW_FLARE_DROP_ZONE event=drop_failed zone=%1 position=%2", owner.GetName(), dropPoint, level: LogLevel.WARNING);
			ScheduleNextDrop();
			return;
		}

		m_aDrops.Insert(drop);
		if (m_bLogDropDetails)
		{
			m_iDropCount++;
			PrintFormat("TW_FLARE_DROP_ZONE event=drop zone=%1 index=%2 position=%3 terrainY=%4 heightOffset=%5 deployY=%6 hue=%7 rgb=%8 alive=%9",
				owner.GetName(), m_iDropCount, dropPoint, terrainY, heightOffset, terrainY + heightOffset,
				hue, string.Format("%1,%2,%3", red, green, blue), alive + 1, level: LogLevel.DEBUG);
		}
		ScheduleNextDrop();
	}

	protected float GetDropSurfaceY(vector point)
	{
		return SCR_TerrainHelper.GetTerrainY(point, GetOwner().GetWorld());
	}

	// Rejection sampling over the outline's bounding box. Among valid points,
	// weighted reservoir sampling gives nearby points a lower (nonzero) chance
	// without imposing a minimum separation on small or narrow polygons.
	protected bool PickDropPoint(out vector dropPoint)
	{
		float totalWeight = 0;
		bool found = false;
		for (int attempt = 0; attempt < GROUND_POINT_ATTEMPTS; attempt++)
		{
			vector candidate = Vector(
				Math.RandomFloatInclusive(m_vFootprintMin[0], m_vFootprintMax[0]),
				0,
				Math.RandomFloatInclusive(m_vFootprintMin[2], m_vFootprintMax[2]));
			if (!Math2D.IsPointInPolygonXZ(m_aFootprint, candidate))
				continue;

			float weight = GetSpacingWeight(candidate);
			totalWeight += weight;
			if (!found || Math.RandomFloat(0, totalWeight) < weight)
				dropPoint = candidate;
			found = true;
		}
		return found;
	}

	protected float GetSpacingWeight(vector candidate)
	{
		if (m_fSpacingRadius <= 0)
			return 1;

		float radiusSquared = m_fSpacingRadius * m_fSpacingRadius;
		float nearestSquared = radiusSquared;
		foreach (TW_MortarFlareDropComponent drop : m_aDrops)
		{
			if (!drop || !drop.IsFlareAlive())
				continue;

			// A pending flare uses its target. Once deployed, use the visible
			// flare's current horizontal position, even if it has drifted.
			IEntity other = drop.GetFlare();
			if (!other || other.IsDeleted())
				other = drop.GetOwner();
			if (!other || other.IsDeleted())
				continue;

			vector position = other.GetOrigin();
			float dx = candidate[0] - position[0];
			float dz = candidate[2] - position[2];
			float distanceSquared = dx * dx + dz * dz;
			if (distanceSquared < nearestSquared)
				nearestSquared = distanceSquared;
		}
		return Math.Max(MIN_NEARBY_WEIGHT, nearestSquared / radiusSquared);
	}

	// Vanilla deletes a drop entity once its flare child is gone. A drop
	// entity still standing after its flare burned out is deleted here so
	// spent drops never accumulate under the zone.
	protected int CountLiveFlares()
	{
		int alive = 0;
		for (int i = m_aDrops.Count() - 1; i >= 0; i--)
		{
			TW_MortarFlareDropComponent drop = m_aDrops[i];
			if (drop && drop.IsFlareAlive())
			{
				alive++;
				continue;
			}
			if (drop)
			{
				IEntity dropEntity = drop.GetOwner();
				if (dropEntity && !dropEntity.IsDeleted())
					RplComponent.DeleteRplEntity(dropEntity, false);
			}
			m_aDrops.Remove(i);
		}
		return alive;
	}
}
