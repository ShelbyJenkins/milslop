enum MP_EVehicleSpawnPlacement
{
	POLYGON,
	FIXED_PAD
}

class MP_VehicleAreaSlot
{
	vector m_vTransform[4];
	vector m_vMins;
	vector m_vMaxs;
	ref VDEP_SpawnResult m_Result;
	bool m_bWater;
}

// Place a surface-specific subclass or the combined amphibious area.
[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Shared spawn area behavior.", color: "255 140 0 255", style: "box", insertable: false)]
class MP_VehicleSpawnAreaEntityClass : MP_VehiclePadEntityClass
{
#ifdef WORKBENCH
	static override void _WB_OnCreate(WorldEditorAPI api, IEntitySource src)
	{
		if (api.IsPrefabEditMode() || api.UndoOrRedoIsRestoring())
			return;
		MP_EVehicleSpawnPlacement placement;
		if (src.Get("m_ePlacement", placement) && placement == MP_EVehicleSpawnPlacement.FIXED_PAD)
			return;
		for (int i = 0; i < src.GetNumChildren(); i++)
		{
			if (src.GetChild(i).GetClassName().ToType().IsInherited(PolylineShapeEntity))
				return;
		}

		// Create local vertices only on placement, never on world/script reload.
		string polygonClass = "MP_VehicleSpawnPolygonEntity";
		if (src.GetClassName().ToType().IsInherited(MP_GroundSpawnAreaEntity)) polygonClass = "MP_GroundSpawnPolygonEntity";
		IEntitySource outline = api.CreateEntity(polygonClass, "", src.GetLayerID(), src, vector.Zero, vector.Zero);
		if (!outline)
			return;
		array<vector> points = { "30 0 0", "21.213 0 21.213", "0 0 30", "-21.213 0 21.213",
			"-30 0 0", "-21.213 0 -21.213", "0 0 -30", "21.213 0 -21.213" };
		api.BeginEditSequence(outline);
		api.CreateComponent(outline, "Hierarchy");
		api.SetVariableValue(outline, null, "IsClosed", "1");
		api.SetVariableValue(outline, null, "LineColor", "255 140 0 255");
		foreach (int index, vector point : points)
		{
			api.CreateObjectArrayVariableMember(outline, null, "Points", "ShapePoint", index);
			api.SetVariableValue(outline, { new ContainerIdPathEntry("Points", index) }, "Position", string.Format("%1 %2 %3", point[0], point[1], point[2]));
		}
		api.EndEditSequence(outline);
	}
#endif
}

class MP_VehicleSpawnAreaEntity : MP_VehiclePadEntity
{
	[Attribute("0", UIWidgets.ComboBox, "Polygon searches inside the closed child outline. Fixed Pad uses this entity's position and heading; no polygon is needed and any outline is ignored.", enums: ParamEnumArray.FromEnum(MP_EVehicleSpawnPlacement), category: "MotorPool/Area")]
	protected MP_EVehicleSpawnPlacement m_ePlacement;

	// Preview uses the default slope limit; runtime uses VoroDeploy's session.
	protected static const float PREVIEW_MIN_TERRAIN_NORMAL_Y = 0.85;
	protected static const float PREVIEW_ACTOR_CLEARANCE_M = 2.125;
	protected static const int MAX_VALIDATION_PLACEMENTS = 256;
	// Kerbs and road edges lower than this inside a slot's box are left to the
	// vehicle's suspension.
	protected static const float BOX_GROUND_CLEARANCE_M = 0.5;

	protected MP_VehicleSpawnPolygonEntity m_Polygon;
	protected vector m_vPlanFrame[4];
	protected vector m_vSlotMins;
	protected vector m_vSlotMaxs;
	protected ref VDEP_PlayAreaPolygon m_Outline;
	protected ref array<vector> m_aOutlinePoints;
	protected ref array<ref MP_VehicleAreaSlot> m_aPreviewSlots;
	protected string m_sPreviewFailure;
	protected int m_iSearchSequence;

	bool UsesWaterAt(vector position) { return SpawnsOnWater(); }
	bool OutlineContains(vector position) { return m_Outline && m_Outline.Contains(position.InvMultiply4(m_vPlanFrame)); }

	override bool IsExactPadSource()
	{
		return m_ePlacement == MP_EVehicleSpawnPlacement.FIXED_PAD;
	}

	override bool TryBuildBindings(notnull array<ref VDEP_SpawnPadBinding> bindings, out string failureReason)
	{
		if (IsExactPadSource())
			return super.TryBuildBindings(bindings, failureReason);
		failureReason = "area_requires_placement_request";
		return false;
	}

	// Runtime plans are local to the caller. Nothing is registered as an exact
	// pad or reused from the editor preview or an earlier request.
	VDEP_ESpawnFailure Plan(array<ref VDEP_SpawnPlacementQuery> queries, array<ref MP_PadCrewRecord> records,
		out array<ref MP_VehicleAreaSlot> placements, out string reason)
	{
		VDEP_SpawnRequest leader = queries[0].m_Request;
		int sequence;
		if (leader.m_iRequestId > 0)
		{
			m_iSearchSequence = (m_iSearchSequence + 1) % 1024;
			sequence = m_iSearchSequence;
		}
		MP_PadSpawnContext context = MP_PadSpawnContext.Cast(leader.m_Context);
		int clearanceSamplesScanned;
		if (context)
			clearanceSamplesScanned = context.m_iClearanceSamplesScanned;
		VDEP_ESpawnFailure failure = Search(queries.Count(), queries, records, sequence,
			clearanceSamplesScanned, placements, reason);
		if (context)
			context.m_iClearanceSamplesScanned = clearanceSamplesScanned;
		foreach (int index, MP_VehicleAreaSlot placement : placements)
			queries[index].m_Request.m_ActorProfile.m_bWaterborne = placement.m_bWater;
		return failure;
	}

	// A fixed work limit makes startup independent of frame time.
	bool ValidatePlacement(VDEP_SpawnPlacementQuery query, out string reason)
	{
		if (!ValidateAuthoring(reason)) return false;
		array<ref MP_VehicleAreaSlot> slots = {};
		SearchGap(1, {query}, null, ActorClearance(query), 0, 0, m_Polygon.m_iSearchSamples, 0,
			slots, reason, MAX_VALIDATION_PLACEMENTS);
		return !slots.IsEmpty();
	}

	bool ValidateAuthoring(out string failureReason)
	{
		failureReason = "";
		m_Polygon = null;
		SCR_EEntitySpawnerSlotType slotType;
		bool invalidLifetime = m_fVehicleLifetimeSeconds < 0 || m_fVehicleLifetimeSeconds > 604800;
		if (!GetSlot(slotType, m_vSlotMins, m_vSlotMaxs)
			|| m_vSlotMaxs[0] <= m_vSlotMins[0] || m_vSlotMaxs[2] <= m_vSlotMins[2] || invalidLifetime)
		{
			failureReason = "area_settings_invalid";
			return false;
		}
		IEntity child = GetChildren();
		while (child)
		{
			PolylineShapeEntity shape = PolylineShapeEntity.Cast(child);
			if (shape)
			{
				if (m_Polygon || !MP_VehicleSpawnPolygonEntity.Cast(shape))
				{
					failureReason = "area_needs_one_closed_child_polyline";
					return false;
				}
				m_Polygon = MP_VehicleSpawnPolygonEntity.Cast(shape);
			}
			child = child.GetSibling();
		}
		array<vector> points;
		if (!VDEP_PolygonFootprint.GetWorldFootprint(m_Polygon, points))
		{
			failureReason = "area_needs_one_closed_child_polyline";
			return false;
		}
		if (!m_Polygon.HasValidSettings())
		{
			failureReason = "area_settings_invalid";
			return false;
		}
		vector forward = VectorToParent(vector.Forward);
		forward[1] = 0;
		forward.Normalize();
		Math3D.DirectionAndUpMatrix(forward, vector.Up, m_vPlanFrame);
		m_vPlanFrame[3] = GetOrigin();
		m_aOutlinePoints = {};
		foreach (vector point : points)
			m_aOutlinePoints.Insert(point.InvMultiply4(m_vPlanFrame));
		m_Outline = new VDEP_PlayAreaPolygon();
		m_Outline.Configure(m_aOutlinePoints);
		if (!m_Outline.IsValid())
		{
			failureReason = "area_outline_invalid";
			return false;
		}

		return true;
	}

	protected VDEP_ESpawnFailure Search(int count, array<ref VDEP_SpawnPlacementQuery> queries,
		array<ref MP_PadCrewRecord> records, int sequence, inout int clearanceSamplesScanned,
		out array<ref MP_VehicleAreaSlot> placements, out string failureReason)
	{
		placements = {};
		if (!ValidateAuthoring(failureReason))
			return VDEP_ESpawnFailure.INVALID_REQUEST;
		float actorClearance = PREVIEW_ACTOR_CLEARANCE_M;
		if (queries)
			actorClearance = ActorClearance(queries[0]);
		else
			count = m_Polygon.m_iMaximumVehicles;

		array<ref MP_VehicleAreaSlot> reservations = {};
		BuildReservations(records, actorClearance, reservations);

		float gap = m_Polygon.m_fVehicleGap;
		int attempts = 1;
		int sampleCount = m_Polygon.m_iSearchSamples;
		int clearanceSamples = sampleCount;
		if (gap > 0)
		{
			attempts = 4;
			clearanceSamples = sampleCount / 2;
		}
		int clearanceOffset = sequence * sampleCount;
		int preferredOffset = clearanceOffset + clearanceSamples;
		int preferredSamples = sampleCount - clearanceSamples;
		int budgetMs = m_Polygon.m_iSearchBudgetMs;
		int clearanceBudgetMs = Math.Max(1, budgetMs / 2);
		int started = System.GetTickCount();
		for (int attempt = 0; attempt < attempts; attempt++)
		{
			int remainingMs = budgetMs - (System.GetTickCount() - started);
			int passesLeft = attempts - attempt;
			int offset = clearanceOffset;
			int samples = clearanceSamples;
			int passBudgetMs = remainingMs;
			if (passesLeft == 1)
			{
				gap = 0;
				passBudgetMs = Math.Max(1, remainingMs);
			}
			else
			{
				int preferredMs = remainingMs - clearanceBudgetMs;
				if (preferredMs <= 0)
					continue;
				passBudgetMs = Math.Max(1, preferredMs / (passesLeft - 1));
				offset = preferredOffset;
				samples = preferredSamples / (passesLeft - 1);
			}

			// Slots found with a larger gap still fit when the gap is relaxed.
			int scanned = SearchGap(count, queries, reservations, actorClearance, offset, gap, samples,
				passBudgetMs, placements, failureReason);
			if (passesLeft == 1)
				clearanceSamplesScanned += scanned;
			else
			{
				preferredOffset += scanned;
				preferredSamples -= scanned;
			}
			if (placements.Count() == count) break;
			gap *= 0.5;
		}
		if (!placements.IsEmpty())
		{
			clearanceSamplesScanned = 0;
			failureReason = "";
			return VDEP_ESpawnFailure.NONE;
		}

		// Finish one full sample allotment at required clearance before backing
		// off for capacity. Time-limited attempts contribute to that allotment.
		int clearanceSampleTarget = sampleCount / attempts;
		failureReason += string.Format(" clearanceSamples=%1/%2", clearanceSamplesScanned, clearanceSampleTarget);
		if (clearanceSamplesScanned < clearanceSampleTarget)
			return VDEP_ESpawnFailure.SEARCH_BUDGET_EXHAUSTED;
		clearanceSamplesScanned = 0;
		return VDEP_ESpawnFailure.CAPACITY_EXHAUSTED;
	}

	protected float ActorClearance(VDEP_SpawnPlacementQuery query)
	{
		VDEP_SpawnActorProfile profile = query.m_Request.m_ActorProfile;
		return profile.m_fRadius + profile.m_fSeparationTolerance * 0.5;
	}

	// Newly spawned bodies may not be indexed by physics until next frame.
	protected void BuildReservations(array<ref MP_PadCrewRecord> records, float actorClearance,
		notnull array<ref MP_VehicleAreaSlot> reservations)
	{
		if (!records)
			return;
		foreach (MP_PadCrewRecord record : records)
		{
			if (!record.m_Vehicle || record.m_Vehicle.IsDeleted())
				continue;
			MP_VehicleAreaSlot reservation = new MP_VehicleAreaSlot();
			record.m_Vehicle.GetWorldTransform(reservation.m_vTransform);
			GetProjectedBounds(reservation.m_vTransform, record.m_vSlotMins, record.m_vSlotMaxs,
				actorClearance, reservation.m_vMins, reservation.m_vMaxs);
			reservations.Insert(reservation);
		}
	}

	protected int SearchGap(int count, array<ref VDEP_SpawnPlacementQuery> queries,
		array<ref MP_VehicleAreaSlot> reservations, float actorClearance,
		int offset, float gap, int samples, int budgetMs, notnull array<ref MP_VehicleAreaSlot> placements,
		out string failureReason, int placementLimit = int.MAX)
	{
		int started = System.GetTickCount();
		failureReason = "";
		vector mins = m_vSlotMins;
		vector maxs = m_vSlotMaxs;
		int sampled, checked, outlineRejected, queryRejected, surfaceRejected, supportRejected, blocked;
		string queryFailure;
		// Low-discrepancy samples cover concave outlines without fixed rows.
		// Change the sequence for each runtime request and trace the world afresh.
		for (int sampleIndex = 1; sampleIndex <= samples; sampleIndex++)
		{
			if (sampleIndex > 1 && budgetMs > 0 && System.GetTickCount() - started >= budgetMs)
				break;
			sampled++;
			vector position = m_Outline.GetSamplePoint(VDEP_SpawnGeometryComponent.StructuredRadicalInverse(offset + sampleIndex, 2), VDEP_SpawnGeometryComponent.StructuredRadicalInverse(offset + sampleIndex, 3));
			vector flatMins = position + Vector(mins[0], 0, mins[2]);
			vector flatMaxs = position + Vector(maxs[0], 0, maxs[2]);
			if (!FitsOutline(flatMins, flatMaxs, gap) || OverlapsPlan(flatMins, flatMaxs, placements, gap)
				|| OverlapsPlan(flatMins, flatMaxs, reservations, gap))
			{
				outlineRejected++;
				continue;
			}
			MP_VehicleAreaSlot candidate = new MP_VehicleAreaSlot();
			vector worldPosition = position.Multiply4(m_vPlanFrame);
			candidate.m_bWater = UsesWaterAt(worldPosition);
			if (queries)
			{
				if (checked++ == placementLimit)
				{
					failureReason = string.Format("could not confirm a slot in %1 placement checks. Narrow the polygon to a clear area.", placementLimit);
					return sampled;
				}
				// Each request keeps the selected surface for VoroDeploy's final recheck.
				VDEP_SpawnPlacementQuery query = queries[placements.Count()];
				query.m_Request.m_ActorProfile.m_bWaterborne = candidate.m_bWater;
				if (!query.m_Geometry.ResolvePlacementCandidate(query, worldPosition, m_vPlanFrame[2], candidate.m_Result))
				{
					queryRejected++;
					if (candidate.m_Result) queryFailure = candidate.m_Result.m_sDetail;
					continue;
				}
				worldPosition = candidate.m_Result.m_vPosition;
			}
			if (!TryPlaceSurfaceSlot(worldPosition, m_vPlanFrame[2], mins, maxs, candidate.m_vTransform, queries != null))
			{
				surfaceRejected++;
				continue;
			}
			GetProjectedBounds(candidate.m_vTransform, mins, maxs, actorClearance, candidate.m_vMins, candidate.m_vMaxs);
			if (!FitsOutline(candidate.m_vMins, candidate.m_vMaxs, gap)
				|| OverlapsPlan(candidate.m_vMins, candidate.m_vMaxs, placements, gap)
				|| OverlapsPlan(candidate.m_vMins, candidate.m_vMaxs, reservations, gap))
			{
				outlineRejected++;
				continue;
			}
			if (!HasGroundSupport(candidate.m_vTransform, mins, maxs))
			{
				supportRejected++;
				continue;
			}
			if (!IsWorldClear(candidate.m_vTransform, mins, maxs, queries != null, gap))
			{
				blocked++;
				continue;
			}
			placements.Insert(candidate);
			if (placements.Count() == count)
				break;
		}
		if (placements.IsEmpty())
			failureReason = string.Format("searched=%1/%2 elapsedMs=%3/%4 outlineOrSpacing=%5 spawnRules=%6 surface=%7 groundSupport=%8 obstacles=%9",
				sampled, samples, System.GetTickCount() - started, budgetMs,
				outlineRejected, queryRejected, surfaceRejected, supportRejected, blocked) + " lastSpawnFailure=" + queryFailure;
		return sampled;
	}

	bool IsPlacementClear(MP_VehicleAreaSlot slot)
	{
		return IsWorldClear(slot.m_vTransform, m_vSlotMins, m_vSlotMaxs, true, 0);
	}

	// Loaded scenery and current dynamic bodies both block runtime placement.
	// No wreck reclamation or character relocation happens while planning.
	protected bool IsWorldClear(vector transform[4], vector mins, vector maxs, bool runtime, float gap)
	{
		TraceOBB box = new TraceOBB();
		for (int axis = 0; axis < 3; axis++)
			box.Mat[axis] = transform[axis];
		box.Start = transform[3];
		box.Mins = mins;
		box.Maxs = maxs;
		box.Mins[1] = BOX_GROUND_CLEARANCE_M;
		box.Flags = TraceFlags.ENTS;
		box.LayerMask = EPhysicsLayerPresets.Projectile;
		if (UsesWaterAt(transform[3]))
		{
			box.Mins[1] = Math.Min(mins[1], -GetWaterDepth());
			box.Flags |= TraceFlags.WORLD;
		}
		float clearance;
		if (!runtime)
			clearance = GetWorld().TracePosition(box, IsMapObject);
		else if (UsesWaterAt(transform[3]))
			clearance = GetWorld().TracePosition(box, VDEP_GroundValidator.WaterClearanceTraceCallback);
		else
			clearance = GetWorld().TracePosition(box, null);
		if (clearance < 0)
			return false;
		if (gap == 0)
			return true;
		// Driving room belongs between vehicles, not around every rock or kerb.
		vector margin = Vector(gap, 0, gap);
		box.Mins -= margin;
		box.Maxs += margin;
		box.Flags = TraceFlags.ENTS;
		return GetWorld().TracePosition(box, IsVehicle) >= 0;
	}

	protected bool IsVehicle(IEntity ent)
	{
		return VDEP_SpawnSurface.FindParentVehicle(ent) != null;
	}

	protected void ExpandBounds(inout vector mins, inout vector maxs, float gap)
	{
		vector margin = Vector(gap * 0.5, 0, gap * 0.5);
		mins -= margin;
		maxs += margin;
	}

	protected void GetProjectedBounds(vector transform[4], vector mins, vector maxs, float actorClearance, out vector projectedMins, out vector projectedMaxs)
	{
		projectedMins = Vector(float.MAX, 0, float.MAX);
		projectedMaxs = Vector(-float.MAX, 0, -float.MAX);
		for (int corner = 0; corner < 8; corner++)
		{
			vector point = mins;
			for (int axis = 0; axis < 3; axis++)
			{
				if (corner & (1 << axis))
					point[axis] = maxs[axis];
			}
			point = point.Multiply4(transform).InvMultiply4(m_vPlanFrame);
			projectedMins[0] = Math.Min(projectedMins[0], point[0]);
			projectedMins[2] = Math.Min(projectedMins[2], point[2]);
			projectedMaxs[0] = Math.Max(projectedMaxs[0], point[0]);
			projectedMaxs[2] = Math.Max(projectedMaxs[2], point[2]);
		}
		// Each member reserves half the separation tolerance as well as its radius.
		// A narrow vehicle box must still satisfy VoroDeploy's cylinder spacing.
		vector origin = transform[3].InvMultiply4(m_vPlanFrame);
		projectedMins[0] = Math.Min(projectedMins[0], origin[0] - actorClearance);
		projectedMins[2] = Math.Min(projectedMins[2], origin[2] - actorClearance);
		projectedMaxs[0] = Math.Max(projectedMaxs[0], origin[0] + actorClearance);
		projectedMaxs[2] = Math.Max(projectedMaxs[2], origin[2] + actorClearance);
	}

	protected bool OverlapsPlan(vector mins, vector maxs, array<ref MP_VehicleAreaSlot> slots, float gap)
	{
		if (!slots) return false;
		foreach (MP_VehicleAreaSlot slot : slots)
		{
			if (mins[0] < slot.m_vMaxs[0] + gap && maxs[0] > slot.m_vMins[0] - gap
				&& mins[2] < slot.m_vMaxs[2] + gap && maxs[2] > slot.m_vMins[2] - gap)
				return true;
		}
		return false;
	}

	protected bool FitsOutline(vector mins, vector maxs, float gap)
	{
		ExpandBounds(mins, maxs, gap);
		for (int corner = 0; corner < 4; corner++)
		{
			vector point = GetFootprintPoint(corner, mins, maxs);
			if (!m_Outline.Contains(point))
				return false;
		}
		// Four contained corners alone do not exclude a concave notch crossing
		// the box. No polygon edge may enter the rectangle's interior either.
		for (int i = 0; i < m_aOutlinePoints.Count(); i++)
		{
			if (SegmentEntersBox(m_aOutlinePoints[i], m_aOutlinePoints[(i + 1) % m_aOutlinePoints.Count()], mins, maxs))
				return false;
		}
		return true;
	}

	protected bool SegmentEntersBox(vector start, vector end, vector mins, vector maxs)
	{
		float entry = 0;
		float exit = 1;
		for (int axis = 0; axis <= 2; axis += 2)
		{
			float delta = end[axis] - start[axis];
			float low = mins[axis] + 0.001;
			float high = maxs[axis] - 0.001;
			if (Math.AbsFloat(delta) < 0.00001)
			{
				if (start[axis] <= low || start[axis] >= high)
					return false;
				continue;
			}
			float first = (low - start[axis]) / delta;
			float last = (high - start[axis]) / delta;
			entry = Math.Max(entry, Math.Min(first, last));
			exit = Math.Min(exit, Math.Max(first, last));
			if (entry >= exit)
				return false;
		}
		return true;
	}

	protected bool HasGroundSupport(vector transform[4], vector mins, vector maxs)
	{
		return true;
	}

	protected bool TryPlaceSurfaceSlot(vector position, vector forward, vector mins, vector maxs, out vector transform[4], bool resolved)
	{
		BaseWorld world = GetWorld();
		if (UsesWaterAt(position))
		{
			float waterY;
			if (!MP_PadVehicleSpawnComponent.TryGetStillWaterY(world, position, waterY))
				return false;
			position[1] = waterY;
			float centreDepth = waterY - world.GetSurfaceY(position[0], position[2]);
			Math3D.DirectionAndUpMatrix(forward, vector.Up, transform);
			transform[3] = position;
			for (int corner = 0; corner < 4; corner++)
			{
				vector sample = GetFootprintPoint(corner, mins, maxs).Multiply4(transform);
				if (!MP_PadVehicleSpawnComponent.TryGetStillWaterY(world, sample, waterY)
					|| waterY - world.GetSurfaceY(sample[0], sample[2]) < GetWaterDepth())
					return false;
				position[1] = Math.Max(position[1], waterY);
			}
			// Sloping rivers need the same highest-surface placement as spawned hulls.
			transform[3] = position;
			return centreDepth >= GetWaterDepth();
		}

		if (!resolved)
			position[1] = world.GetSurfaceY(position[0], position[2]) + 0.01;
		vector up = VDEP_GroundValidator.GetTerrainNormal(world, position);
		Math3D.DirectionAndUpMatrix(forward - up * vector.Dot(forward, up), up, transform);
		transform[3] = position;
		return resolved || up[1] >= PREVIEW_MIN_TERRAIN_NORMAL_Y;
	}

	// The four corners of a slot's footprint.
	protected vector GetFootprintPoint(int corner, vector slotMins, vector slotMaxs)
	{
		vector point = slotMins;
		if (corner & 1)
			point[0] = slotMaxs[0];
		if (corner & 2)
			point[2] = slotMaxs[2];
		return point;
	}

	// Preview checks map objects; runtime placement also checks dynamic bodies.
	protected bool IsMapObject(IEntity ent)
	{
		return ent && ent.IsLoaded() && VDEP_GroundValidator.WaterClearanceTraceCallback(ent);
	}

#ifdef WORKBENCH
	protected float m_fPreviewAge;

	override protected bool IsWorkbenchPreviewVisible()
	{
		if (!super.IsWorkbenchPreviewVisible())
			return false;
		if (IsExactPadSource())
			return true;
		WorldEditorAPI api = _WB_GetEditorAPI();
		for (int index = 0; index < api.GetSelectedEntitiesCount(); index++)
		{
			IEntity selected = api.SourceToEntity(api.GetSelectedEntity(index));
			if (selected == this || (PolylineShapeEntity.Cast(selected) && selected.GetParent() == this))
				return true;
		}
		return false;
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		if (IsExactPadSource())
		{
			super._WB_AfterWorldUpdate(timeSlice);
			return;
		}
		if (!IsWorkbenchPreviewVisible() || GetGame().InPlayMode())
		{
			m_fPreviewAge = 2;
			return;
		}
		m_fPreviewAge += timeSlice;
		if (!m_aPreviewSlots || m_fPreviewAge >= 2)
		{
			int clearanceSamplesScanned;
			Search(0, null, null, 0, clearanceSamplesScanned, m_aPreviewSlots, m_sPreviewFailure);
			m_fPreviewAge = 0;
		}
		SCR_EEntitySpawnerSlotType slotType;
		vector mins, maxs;
		if (!GetSlot(slotType, mins, maxs))
			return;
		foreach (MP_VehicleAreaSlot slot : m_aPreviewSlots)
		{
			DrawWorkbenchClearanceBox(((mins + maxs) * 0.5).Multiply4(slot.m_vTransform), slot.m_vTransform, (maxs - mins) * 0.5, Color.ORANGE);
			Shape.CreateArrow(slot.m_vTransform[3], slot.m_vTransform[3] + slot.m_vTransform[2] * 4, 0.35, Color.GREEN, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
		}
		int color = Color.GREEN;
		string label = "Area needs one closed spawn polygon";
		if (m_Polygon) label = string.Format("%1: ~%2 fit\nTarget: %3", m_sPadKey, m_aPreviewSlots.Count(), m_Polygon.m_iPreviewTarget);
		if (m_Polygon && m_aPreviewSlots.Count() == m_Polygon.m_iMaximumVehicles)
			label = string.Format("%1: ~%2+ fit (limit)\nTarget: %3", m_sPadKey, m_aPreviewSlots.Count(), m_Polygon.m_iPreviewTarget);
		if (m_sPreviewFailure == "area_settings_invalid")
			label = "Check vehicle slot and area settings";
		else if (m_sPreviewFailure == "area_needs_one_closed_child_polyline")
			label = "Area needs one closed spawn polygon";
		else if (m_sPreviewFailure == "area_outline_invalid")
			label = "Outline crosses itself or has no area";
		if (!m_sPreviewFailure.IsEmpty() || m_aPreviewSlots.IsEmpty() || (m_Polygon && m_aPreviewSlots.Count() < m_Polygon.m_iPreviewTarget))
			color = Color.RED;
		vector origin = GetOrigin();
		if (m_Polygon)
		{
			origin = m_Polygon.GetOrigin();
			array<vector> points;
			if (VDEP_PolygonFootprint.GetWorldFootprint(m_Polygon, points))
			{
				origin = vector.Zero;
				foreach (vector point : points) origin += point;
				origin /= points.Count();
			}
		}
		vector forward = VectorToParent(vector.Forward);
		forward[1] = 0;
		forward.Normalize();
		Shape.CreateArrow(origin, origin + forward * 4, 0.35, Color.GREEN, ShapeFlags.ONCE | ShapeFlags.NOZBUFFER);
		DebugTextWorldSpace.Create(GetWorld(), label, DebugTextFlags.ONCE | DebugTextFlags.CENTER, origin[0], origin[1] + 3, origin[2], 16, color, 0xB0000000);
	}
#endif
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Spawns vehicles on land. Placement selects a closed child polygon search or a fixed pad at this entity. Local +Z sets vehicle heading. Polygon preview boxes illustrate approximate capacity only.", color: "255 140 0 255", style: "box")]
class MP_GroundSpawnAreaEntityClass : MP_VehicleSpawnAreaEntityClass
{
}

class MP_GroundSpawnAreaEntity : MP_VehicleSpawnAreaEntity
{
	override protected bool HasGroundSupport(vector transform[4], vector mins, vector maxs)
	{
		BaseWorld world = GetWorld();
		int across = Math.Ceil(maxs[0] - mins[0]);
		int along = Math.Ceil(maxs[2] - mins[2]);
		for (int x = 0; x <= across; x++)
		{
			for (int z = 0; z <= along; z++)
			{
				vector point = Vector(Math.Lerp(mins[0], maxs[0], x * 1.0 / across), 0, Math.Lerp(mins[2], maxs[2], z * 1.0 / along)).Multiply4(transform);
				float terrainY = world.GetSurfaceY(point[0], point[2]);
				if (Math.AbsFloat(terrainY - point[1]) > m_Polygon.GetGroundTolerance())
					return false;
				point[1] = terrainY;
				float waterY;
				if (MP_PadVehicleSpawnComponent.TryGetStillWaterAboveTerrain(world, point, waterY))
					return false;
			}
		}
		return true;
	}
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Spawns floating vehicles on still water. Placement selects a closed child polygon search or a fixed pad at this entity. Local +Z sets vehicle heading. Polygon preview boxes illustrate approximate capacity only.", color: "255 140 0 255", style: "box")]
class MP_WaterSpawnAreaEntityClass : MP_VehicleSpawnAreaEntityClass
{
}

class MP_WaterSpawnAreaEntity : MP_VehicleSpawnAreaEntity
{
	[Attribute("2", UIWidgets.EditBox, "Minimum clear depth below the water surface beneath every corner of each slot. Increase for deeper hulls.", "0.1 20 0.1", category: "MotorPool/Water")]
	protected float m_fWaterDepth;

	override bool SpawnsOnWater() { return true; }
	override float GetWaterDepth() { return m_fWaterDepth; }
}

[EntityEditorProps(category: "GameScripted/MotorPool/Authoring", description: "Searches one closed child polyline for ground or water positions. The vehicle must float. Ground tolerance and water depth apply to their respective surfaces; slots crossing the shoreline are rejected.", color: "255 140 0 255", style: "box")]
class MP_AmphibiousSpawnAreaEntityClass : MP_GroundSpawnAreaEntityClass
{
}

class MP_AmphibiousSpawnAreaEntity : MP_GroundSpawnAreaEntity
{
	[Attribute("2", UIWidgets.EditBox, "Minimum clear depth below the water surface beneath every corner of a water slot.", "0.1 20 0.1", category: "MotorPool/Water")]
	protected float m_fWaterDepth;

	override bool CanSpawnOnWater() { return true; }
	override float GetWaterDepth() { return m_fWaterDepth; }

	override bool UsesWaterAt(vector position)
	{
		float waterY;
		return MP_PadVehicleSpawnComponent.TryGetStillWaterY(GetWorld(), position, waterY);
	}

	override protected bool HasGroundSupport(vector transform[4], vector mins, vector maxs)
	{
		return UsesWaterAt(transform[3]) || super.HasGroundSupport(transform, mins, maxs);
	}
}
