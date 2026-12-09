// Compiles and validates the world's Core-owned warm-up areas. Consuming game
// modes call CompileWorld during their own world compilation to obtain the
// authored areas with their geo markers, and world validators call it directly
// to fail server start on invalid authoring. Core validates only Mil Slop
// invariants; how a mode maps its teams onto geo markers is that mode's
// contract.
//
// Marker positions are deliberately NOT required to lie inside the area
// polygon: geo markers are pure horizontal-distance signal points and shipping
// worlds author them well outside the staging footprint.

class MS_CompiledWorldWarmupArea
{
	MS_WarmUpAreaDefEntity m_Area;
	int m_iWarmupAreaId;
	// Enabled geo markers in authored declaration order. Empty means the area
	// serves teamless staging only.
	ref array<MS_WarmUpAreaTeamGeoMarkerEntity> m_aGeoMarkers = {};

	MS_WarmUpAreaTeamGeoMarkerEntity FindGeoMarkerById(int geoId)
	{
		foreach (MS_WarmUpAreaTeamGeoMarkerEntity marker : m_aGeoMarkers)
		{
			if (marker && marker.GetWarmupAreaTeamGeoId() == geoId)
				return marker;
		}
		return null;
	}

	bool HasGeoMarkerId(int geoId)
	{
		return FindGeoMarkerById(geoId) != null;
	}
}

class MS_WarmUpAreaCompiler
{
	// Pure id-set validation shared by the world compile and by consumers that
	// re-check copied id lists. Ids must be positive and unique within the set.
	static bool ValidateIdSet(
		notnull array<int> ids,
		out string failureDetail)
	{
		failureDetail = "";
		foreach (int idIndex, int id : ids)
		{
			if (id <= 0)
			{
				failureDetail = string.Format("id_invalid:%1", id);
				return false;
			}
			for (int priorIndex = 0; priorIndex < idIndex; priorIndex++)
			{
				if (ids[priorIndex] == id)
				{
					failureDetail = string.Format("id_duplicate:%1", id);
					return false;
				}
			}
		}
		return true;
	}

	// Compiles every enabled warm-up area of the given world. A world with no
	// WarmUpAreas group compiles to an empty list, which is valid: worlds
	// without warm-up staging simply author none.
	static bool CompileWorld(
		BaseWorld world,
		notnull array<ref MS_CompiledWorldWarmupArea> outAreas,
		out string failureReason)
	{
		outAreas.Clear();
		failureReason = "";

		array<MS_WarmUpAreasGroupEntity> groups = {};
		MS_WarmUpAreasGroupEntity.CollectRegisteredGroups(world, groups);
		if (groups.IsEmpty())
			return true;
		if (groups.Count() > 1)
		{
			failureReason = string.Format(
				"ms_warmup_groups_invalid:%1",
				groups.Count()
			);
			return false;
		}

		MS_WarmUpAreasGroupEntity group = groups[0];
		if (!MS_WorldRootEntity.Cast(group.GetParent()))
		{
			failureReason = string.Format(
				"ms_warmup_group_misparented:%1",
				group.GetName()
			);
			return false;
		}

		array<MS_WarmUpAreaDefEntity> areas = {};
		MS_WarmUpAreaDefEntity.CollectRegisteredAreas(world, areas);
		array<int> areaIds = {};
		foreach (MS_WarmUpAreaDefEntity area : areas)
		{
			if (!area.IsAuthoringEnabled())
				continue;

			if (area.IsPrefabInstance())
			{
				failureReason = string.Format(
					"ms_warmup_area_prefab_instance:%1",
					area.GetName()
				);
				return false;
			}
			if (area.GetParent() != group)
			{
				failureReason = string.Format(
					"ms_warmup_area_misparented:%1",
					area.GetName()
				);
				return false;
			}
			int areaId = area.GetWarmupAreaId();
			if (areaId <= 0)
			{
				failureReason = string.Format(
					"ms_warmup_area_id_invalid:%1",
					area.GetName()
				);
				return false;
			}
			if (areaIds.Contains(areaId))
			{
				failureReason = string.Format(
					"ms_duplicate_warmup_area_id:%1",
					areaId
				);
				return false;
			}
			array<vector> footprint;
			if (!area.GetWorldFootprint(footprint) || !MS_PolygonFootprint.IsValid(footprint))
			{
				failureReason = string.Format(
					"ms_warmup_geometry_invalid:%1",
					areaId
				);
				return false;
			}

			MS_CompiledWorldWarmupArea compiledArea = new MS_CompiledWorldWarmupArea();
			compiledArea.m_Area = area;
			compiledArea.m_iWarmupAreaId = areaId;
			areaIds.Insert(areaId);
			outAreas.Insert(compiledArea);
		}

		array<MS_WarmUpAreaTeamGeoMarkerEntity> markers = {};
		MS_WarmUpAreaTeamGeoMarkerEntity.CollectRegisteredMarkers(
			world,
			markers
		);
		foreach (MS_WarmUpAreaTeamGeoMarkerEntity marker : markers)
		{
			if (!marker.IsAuthoringEnabled())
				continue;

			MS_WarmUpAreaDefEntity owningArea = marker.FindOwningWarmupArea();
			if (!owningArea)
			{
				failureReason = string.Format(
					"ms_warmup_marker_misparented:%1",
					marker.GetName()
				);
				return false;
			}
			if (!owningArea.IsAuthoringEnabled())
				continue;

			MS_CompiledWorldWarmupArea compiledArea = FindCompiledAreaByEntity(
				outAreas,
				owningArea
			);
			if (!compiledArea)
			{
				failureReason = string.Format(
					"ms_warmup_marker_misparented:%1",
					marker.GetName()
				);
				return false;
			}
			int geoId = marker.GetWarmupAreaTeamGeoId();
			if (geoId <= 0)
			{
				failureReason = string.Format(
					"ms_warmup_geo_id_invalid:%1:%2",
					compiledArea.m_iWarmupAreaId,
					geoId
				);
				return false;
			}
			if (compiledArea.HasGeoMarkerId(geoId))
			{
				failureReason = string.Format(
					"ms_duplicate_warmup_geo_id:%1:%2",
					compiledArea.m_iWarmupAreaId,
					geoId
				);
				return false;
			}
			compiledArea.m_aGeoMarkers.Insert(marker);
			// The resolved world position, because layer-authored marker
			// coords are LOCAL to the (possibly rotated and scaled) area:
			// this line is what exposes a marker that landed off-map.
			PrintFormat(
				"MS_WARMUP event=geo_marker_compiled area=%1 geoId=%2 position=%3",
				compiledArea.m_iWarmupAreaId,
				geoId,
				marker.GetSignalPosition(),
				level: LogLevel.DEBUG
			);
		}

		// A single marker can never be chosen by comparing distances, so it is
		// always an authoring mistake. Zero markers is a deliberate teamless
		// staging area.
		foreach (MS_CompiledWorldWarmupArea markerCheckArea : outAreas)
		{
			if (markerCheckArea.m_aGeoMarkers.IsEmpty())
				continue;
			if (markerCheckArea.m_aGeoMarkers.Count() == 1)
			{
				failureReason = string.Format(
					"ms_warmup_geo_markers_insufficient:%1",
					markerCheckArea.m_iWarmupAreaId
				);
				return false;
			}
			vector fallbackSample;
			if (!markerCheckArea.m_Area.GetFallbackSamplePosition(fallbackSample))
			{
				failureReason = string.Format("ms_warmup_fallback_outside:%1", markerCheckArea.m_iWarmupAreaId);
				return false;
			}
		}

		return true;
	}

	protected static MS_CompiledWorldWarmupArea FindCompiledAreaByEntity(
		notnull array<ref MS_CompiledWorldWarmupArea> areas,
		notnull MS_WarmUpAreaDefEntity areaEntity)
	{
		foreach (MS_CompiledWorldWarmupArea compiledArea : areas)
		{
			if (compiledArea.m_Area == areaEntity)
				return compiledArea;
		}
		return null;
	}

}
