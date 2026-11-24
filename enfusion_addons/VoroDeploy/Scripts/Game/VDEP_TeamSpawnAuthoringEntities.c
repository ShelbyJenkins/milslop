// Workbench-native team-spawn authoring.
//
// Any registered spawn-arena entity may own enabled VDEP_TeamSpawnGroupEntity
// and VDEP_NoSpawnRegionEntity children. Each team group owns one or more ranked
// VDEP_TeamSpawnRegionEntity polygons. The service compiles that hierarchy
// once at game-mode startup. Scenario addons may supply another arena source to
// reuse an external boundary provider without making it a core dependency.

class VDEP_SpawnArenaAuthoringRoot
{
	IEntity m_Entity;
	string m_sArenaKey;
	ref VDEP_PlayArea m_OverallAreaOverride;
	// Optional adapter-owned teamless zone. Standard VoroDeploy authoring uses a
	// TEAMLESS spawn group; external typed hierarchies can publish an existing
	// authored polygon through this same binding contract.
	ref VDEP_PlayArea m_TeamlessAreaOverride;
	ref VDEP_SpawnBatchPolicy m_BatchPolicy;
	// Optional prebuilt bindings supplied by an external typed hierarchy that
	// compiles its own team ownership (for example a playlist tree where team
	// identity is positional). A non-null array marks this arena as
	// binding-authored: policy becomes USE_WHEN_BOUND even when the array is
	// empty, so teams without a binding take the explicit unbound-random path.
	// Override-authored arenas may not also own scanned group or no-spawn
	// entities; mixing fails compilation like inline mixing does.
	ref array<ref VDEP_TeamSpawnAreaBinding> m_aTeamBindingOverrides;
	ref array<ref VDEP_NoSpawnAreaBinding> m_aNoSpawnOverrides;
	// When set, this root's descendants are not scanned for VoroDeploy
	// semantic entities: the external hierarchy compiled its own ownership
	// and supplies finished overrides above, so raw shapes it reuses from
	// this library must not be republished as scanned world authoring.
	bool m_bIgnoreScannedDescendants;

	void VDEP_SpawnArenaAuthoringRoot(
		IEntity entity = null,
		string arenaKey = "",
		VDEP_PlayArea overallAreaOverride = null,
		VDEP_PlayArea teamlessAreaOverride = null,
		VDEP_SpawnBatchPolicy batchPolicy = null)
	{
		m_Entity = entity;
		m_sArenaKey = arenaKey;
		m_OverallAreaOverride = overallAreaOverride;
		m_TeamlessAreaOverride = teamlessAreaOverride;
		m_BatchPolicy = batchPolicy;
	}
}

class VDEP_SpawnArenaAuthoringSource
{
	void Collect(
		BaseWorld world,
		notnull array<ref VDEP_SpawnArenaAuthoringRoot> roots)
	{
		roots.Clear();
	}
}

[ComponentEditorProps(category: "GameScripted/VoroDeploy", description: "Registers an entity as a VoroDeploy arena-authoring root. Parent team and no-spawn region entities beneath the same owner.")]
class VDEP_SpawnArenaConfigurationComponentClass : ScriptComponentClass
{
}

class VDEP_SpawnArenaConfigurationComponent : ScriptComponent
{
	protected static ref array<VDEP_SpawnArenaConfigurationComponent>
		s_aRuntimeConfigurations = {};

	[Attribute("", UIWidgets.EditBox, "Stable arena key used when opening a spawn session.", category: "VoroDeploy/Arena")]
	protected string m_sArenaKey;

	[Attribute("1", UIWidgets.CheckBox, "When the owner is a closed polyline, use its footprint as this arena's overall spawn boundary.", category: "VoroDeploy/Arena")]
	protected bool m_bUseOwnerPolylineAsOverallArea;

	[Attribute("", UIWidgets.Object, "Named-team respawn batching for this arena. Omit to use VoroDeploy defaults.", category: "VoroDeploy/Respawn Batching")]
	protected ref VDEP_SpawnBatchPolicy m_BatchPolicy;
	protected IEntity m_ArenaOwner;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_ArenaOwner = owner;
		if (s_aRuntimeConfigurations.Find(this) == -1)
			s_aRuntimeConfigurations.Insert(this);
	}

	override void OnDelete(IEntity owner)
	{
		int index = s_aRuntimeConfigurations.Find(this);
		if (index != -1)
			s_aRuntimeConfigurations.Remove(index);
		m_ArenaOwner = null;
		super.OnDelete(owner);
	}

	string GetArenaKey()
	{
		return m_sArenaKey;
	}

	bool UsesOwnerPolylineAsOverallArea()
	{
		return m_bUseOwnerPolylineAsOverallArea;
	}

	VDEP_SpawnBatchPolicy GetBatchPolicy()
	{
		if (!m_BatchPolicy)
			return null;
		return m_BatchPolicy.CreateCopy();
	}

	static int CollectRegisteredArenaRoots(
		BaseWorld world,
		notnull array<ref VDEP_SpawnArenaAuthoringRoot> roots)
	{
		roots.Clear();
		for (int index = s_aRuntimeConfigurations.Count() - 1; index >= 0; index--)
		{
			VDEP_SpawnArenaConfigurationComponent configuration =
				s_aRuntimeConfigurations[index];
			IEntity owner;
			if (configuration)
				owner = configuration.m_ArenaOwner;
			if (!owner || owner.IsDeleted())
			{
				s_aRuntimeConfigurations.Remove(index);
				continue;
			}
			if (world && owner.GetWorld() != world)
				continue;
			if (configuration.m_sArenaKey.IsEmpty())
				continue;

			VDEP_PlayArea overallAreaOverride;
			if (configuration.m_bUseOwnerPolylineAsOverallArea)
			{
				PolylineShapeEntity polygon =
					PolylineShapeEntity.Cast(owner);
				if (polygon)
				{
					VDEP_PlayAreaPolylineEntity polygonArea =
						new VDEP_PlayAreaPolylineEntity();
					polygonArea.ConfigureForEntity(polygon);
					overallAreaOverride = polygonArea;
				}
			}

			roots.Insert(new VDEP_SpawnArenaAuthoringRoot(
				owner,
				configuration.m_sArenaKey,
				overallAreaOverride,
				null,
				configuration.GetBatchPolicy()
			));
		}
		return roots.Count();
	}
}

class VDEP_DefaultSpawnArenaAuthoringSource : VDEP_SpawnArenaAuthoringSource
{
	override void Collect(
		BaseWorld world,
		notnull array<ref VDEP_SpawnArenaAuthoringRoot> roots)
	{
		VDEP_SpawnArenaConfigurationComponent.CollectRegisteredArenaRoots(
			world,
			roots
		);
	}
}

[EntityEditorProps(category: "GameScripted/VoroDeploy/Team Spawn Areas", description: "Named-team or teamless spawn group. Parent it beneath a registered arena root and place one or more region polygons beneath it.", color: "255 190 80 255", style: "box")]
class VDEP_TeamSpawnGroupEntityClass : GenericEntityClass
{
}

class VDEP_TeamSpawnGroupEntity : GenericEntity
{
	[Attribute("0", UIWidgets.CheckBox, "Enable this affiliation's authored spawn regions. Disabled groups do not publish regions, but must still have a valid affiliation and team key.", category: "VoroDeploy/Team Spawn Group")]
	protected bool m_bEnabled;

	[Attribute("0", UIWidgets.ComboBox, "Named-team or teamless requests served by this group.", "", ParamEnumArray.FromEnum(VDEP_ESpawnAffiliation), category: "VoroDeploy/Team Spawn Group")]
	protected VDEP_ESpawnAffiliation m_eAffiliation;

	[Attribute("", UIWidgets.EditBox, "Opaque logical team key supplied by the scenario. Required for NAMED_TEAM and empty for TEAMLESS.", category: "VoroDeploy/Team Spawn Group")]
	protected string m_sTeamKey;

	[Attribute("0", UIWidgets.ComboBox, "What to do when every child region is temporarily full. Waiting is the safe default.", "", ParamEnumArray.FromEnum(VDEP_ETeamSpawnCapacityBehavior), category: "VoroDeploy/Team Spawn Group")]
	protected VDEP_ETeamSpawnCapacityBehavior m_eCapacityBehavior;

	bool IsEnabled()
	{
		return m_bEnabled;
	}

	string GetTeamKey()
	{
		return m_sTeamKey;
	}

	VDEP_ESpawnAffiliation GetAffiliation()
	{
		return m_eAffiliation;
	}

	// Identity is required even on disabled starter groups. This keeps a
	// placeholder safe to enable later and lets authoring compilation reject an
	// incomplete world instead of silently ignoring the missing team key.
	bool ValidateAffiliationContract(out string failureReason)
	{
		failureReason = "";
		if (m_eAffiliation == VDEP_ESpawnAffiliation.NAMED_TEAM)
		{
			if (m_sTeamKey.IsEmpty())
			{
				failureReason = "team_key_empty";
				return false;
			}
			return true;
		}
		if (m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
		{
			if (!m_sTeamKey.IsEmpty())
			{
				failureReason = "teamless_key_must_be_empty";
				return false;
			}
			return true;
		}

		failureReason = "affiliation_invalid";
		return false;
	}

	bool TryBuildBinding(
		out VDEP_TeamSpawnAreaBinding binding,
		out string failureReason)
	{
		binding = null;
		failureReason = "";
		if (!m_bEnabled)
		{
			failureReason = "group_disabled";
			return false;
		}
		if (!ValidateAffiliationContract(failureReason))
			return false;

		array<ref VDEP_TeamSpawnRegionBinding> regions = {};
		IEntity child = GetChildren();
		int regionIndex;
		while (child)
		{
			VDEP_TeamSpawnRegionEntity region =
				VDEP_TeamSpawnRegionEntity.Cast(child);
			if (region)
			{
				VDEP_TeamSpawnRegionBinding regionBinding;
				string regionFailure;
				if (!region.TryBuildBinding(
					regionIndex,
					regionBinding,
					regionFailure))
				{
					failureReason = regionFailure;
					return false;
				}
				regions.Insert(regionBinding);
				regionIndex++;
			}
			child = child.GetSibling();
		}

		if (regions.IsEmpty())
		{
			failureReason = "no_region_children";
			return false;
		}

		binding = new VDEP_TeamSpawnAreaBinding();
		if (m_eAffiliation == VDEP_ESpawnAffiliation.TEAMLESS)
		{
			binding.ConfigureTeamlessForTests(
				regions,
				m_eCapacityBehavior
			);
		}
		else
		{
			binding.ConfigureForTests(
				m_sTeamKey,
				regions,
				m_eCapacityBehavior
			);
		}
		return true;
	}

	bool ValidateAuthoring(out string failureReason)
	{
		failureReason = "";
		VDEP_TeamSpawnAreaBinding binding;
		if (!TryBuildBinding(binding, failureReason) || !binding
			|| !binding.m_aRegions)
		{
			return false;
		}
		foreach (VDEP_TeamSpawnRegionBinding region : binding.m_aRegions)
		{
			if (!region || !region.m_Area)
			{
				failureReason = "region_binding_missing_area";
				return false;
			}
			region.m_Area.BeginQuery();
			if (!region.m_Area.IsValid())
			{
				failureReason = "region_geometry_invalid";
				return false;
			}
		}
		return true;
	}
}

[EntityEditorProps(category: "GameScripted/VoroDeploy/Team Spawn Areas", description: "Closed team-spawn polygon. Parent it beneath an enabled VDEP_TeamSpawnGroupEntity and edit its vertices with Workbench's Vector Tool.", color: "255 190 80 255")]
class VDEP_TeamSpawnRegionEntityClass : PolylineShapeEntityClass
{
}

class VDEP_TeamSpawnRegionEntity : PolylineShapeEntity
{
	[Attribute("0", UIWidgets.CheckBox, "Limit the floor search to a height band around the polygon plane instead of using the terrain heightmap. The first polygon point sets the plane height; Floor Search Above And Below sets the distance on each side. A supporting vehicle uses this band automatically. Any clear floor in the band can pass, including exterior ground; a cave ceiling is not required.", category: "Spawn Settings/Vertical Range (Metres)")]
	protected bool m_bUsePolygonHeightRange;

	[Attribute("", UIWidgets.EditBox, "Name of the ship supporting this zone. A zone beneath a vehicle uses that parent directly. Mil Slop binds named arena props to their replacement each round. With CBM loaded, drag a zone near a deck to snap and fill this name. Leave empty without a vehicle parent for terrain.", category: "Spawn Settings")]
	protected string m_sSpawnVehicleName;

	[Attribute("1", UIWidgets.Slider, "Metres on EACH side of the plane through the polygon's first point. 1 means search downward from 1 m above to 1 m below (2 m total). Select the polygon to preview the upper limit in cyan and the lower limit in orange; dragging the slider updates the bounds immediately. Only the supporting floor hit is limited; character height and headroom are checked separately and can extend above the band. Used with Use Polygon Height Range or a supporting vehicle. Keep the distance smaller than the spacing to another floor.", "0.1 5 0.1", category: "Spawn Settings/Vertical Range (Metres)")]
	protected float m_fFloorSearchAboveAndBelow;
	protected Vehicle m_SpawnVehicle;
	protected vector m_VehicleLocalTransform[4];
	protected bool m_bVehicleFrameCaptured;

	void VDEP_TeamSpawnRegionEntity(IEntitySource src, IEntity parent)
	{
		SetEventMask(EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		// Capture before buoyancy or propulsion changes the authored ship pose.
		if (SCR_Global.IsEditMode()) return;
		Vehicle vehicle = FindAuthoredVehicle();
		if (!vehicle) return;
		vector vehicleTransform[4];
		vehicle.GetWorldTransform(vehicleTransform);
		BindSpawnVehicle(vehicle, vehicleTransform);
	}

	protected Vehicle FindAuthoredVehicle()
	{
		Vehicle parent = VDEP_SpawnSurface.FindParentVehicle(GetParent());
		if (parent)
			return parent;
		if (m_sSpawnVehicleName.IsEmpty())
			return null;
		return Vehicle.Cast(GetWorld().FindEntityByName(m_sSpawnVehicleName));
	}

	bool UsesVehicleSurface()
	{
		return !m_sSpawnVehicleName.IsEmpty() || VDEP_SpawnSurface.FindParentVehicle(GetParent()) != null;
	}

	string GetSpawnVehicleName() { return m_sSpawnVehicleName; }

	Vehicle GetSpawnVehicle()
	{
		if (SCR_Global.IsEditMode())
			return FindAuthoredVehicle();
		return m_SpawnVehicle;
	}

	// The arena builder supplies the captured authored pose, before buoyancy
	// changes the new ship. Every round keeps the same deck-local placement.
	void BindSpawnVehicle(Vehicle vehicle, vector authoredVehicleTransform[4])
	{
		vector zoneTransform[4];
		GetWorldTransform(zoneTransform);
		Math3D.MatrixInvMultiply4(authoredVehicleTransform, zoneTransform, m_VehicleLocalTransform);
		m_SpawnVehicle = vehicle;
		m_bVehicleFrameCaptured = true;
	}

	void ReleaseSpawnVehicle(Vehicle expectedVehicle)
	{
		if (m_SpawnVehicle == expectedVehicle)
			m_SpawnVehicle = null;
	}

	void GetSpawnTransform(out vector transform[4])
	{
		GetWorldTransform(transform);
		// Between rounds, geometry stays readable while the unbound surface rejects spawns.
		if (SCR_Global.IsEditMode() || !m_SpawnVehicle || m_SpawnVehicle.IsDeleted())
			return;
		vector vehicleTransform[4];
		m_SpawnVehicle.GetWorldTransform(vehicleTransform);
		Math3D.MatrixMultiply4(vehicleTransform, m_VehicleLocalTransform, transform);
	}

	[Attribute("0 0 1", UIWidgets.Coords, "Solo infantry direction. Edit this property's rotation gizmo around its vertical axis at the first polygon point. The green arrow shows the spawn heading without rotating or reshaping the zone. Infantry batches face their shared centre instead.", "inf inf 0 purpose=direction space=custom", category: "Spawn Settings", precision: 6)]
	protected vector m_vSpawnFacingDirection;

	[Attribute("4", UIWidgets.EditBox, "Maximum infantry batch size for this zone. One releases infantry individually. The selected zone's count and spacing replace the arena's formation limits; arena batching enablement and queue timing still apply.", "1 32 1", category: "Spawn Settings")]
	protected int m_iMaximumBatchSize;

	[Attribute("1.5", UIWidgets.EditBox, "Horizontal distance in metres between neighboring infantry centres on the ring. Standard infantry requires at least 1.25 m; larger actor profiles may increase it.", "1.25 3 0.05", category: "Spawn Settings", precision: 2)]
	protected float m_fBatchNeighborDistance;

	[Attribute("0", UIWidgets.EditBox, "Preference from 0 through 10. Higher-priority regions are tried first while they satisfy the full enemy-safety distance.", "0 10 1", category: "Spawn Settings")]
	protected int m_iPriority;

	[Attribute("-1", UIWidgets.EditBox, "Preferred minimum distance from any enemy for spawns here, in metres. Relaxation steps scale from it. -1 uses the game mode's Preferred Threat Distance.", "-1 100000 0.5", category: "Spawn Settings")]
	protected float m_fPreferredThreatDistance;

	[Attribute("0", UIWidgets.CheckBox, "Prevent other logical teams from spawning inside this region, including teams using overall-random spawning.", category: "Spawn Settings")]
	protected bool m_bExclusive;

	[Attribute("0", UIWidgets.ComboBox, "Ordinary region, designated round-start region that remains reusable, or a region used only at round start. Only one child region per affiliation may be designated.", "", ParamEnumArray.FromEnum(VDEP_ERoundStartRegionUsage), category: "Spawn Settings")]
	protected VDEP_ERoundStartRegionUsage m_eRoundStartUsage;

	[Attribute("0", UIWidgets.ComboBox, "Who may spawn in this region: bots and players, players only, or bots only. A character the region is closed to is never routed here and never lands here through fallback, whichever team it belongs to.", "", ParamEnumArray.FromEnum(VDEP_ERegionSpawners), category: "Spawn Settings")]
	protected VDEP_ERegionSpawners m_eAllowedSpawns;

	[Attribute("0", UIWidgets.EditBox, "Minimum forest value, 0 to 1, from the world's sound map where a character spawns here. Dense woods read 1; open ground, bushes and scattered trees read 0. 0 turns this off. The server stops at start if no valid spawn passes.", "0 1 0.05", category: "Spawn Settings")]
	protected float m_fMinimumForest;

	[Attribute("0", UIWidgets.EditBox, "Minimum town value, 0 to 1, from the world's sound map where a character spawns here. Dense town reads 1. 0 turns this off. The server stops at start if no valid spawn passes.", "0 1 0.05", category: "Spawn Settings")]
	protected float m_fMinimumCity;

	[Attribute("0", UIWidgets.CheckBox, "Accept either enabled Minimum Forest or Minimum City. When unchecked, every enabled minimum must pass. Zero minimums remain disabled.", category: "Spawn Settings")]
	protected bool m_bMatchAnySoundMapFilter;

	VDEP_ERegionSpawners GetAllowedSpawns()
	{
		return m_eAllowedSpawns;
	}

	VDEP_SpawnSurface CaptureSpawnSurface()
	{
		if (!m_bUsePolygonHeightRange && !UsesVehicleSurface())
			return null;
		return VDEP_SpawnSurface.Capture(this, GetSpawnVehicle(), m_fFloorSearchAboveAndBelow);
	}

	vector GetSpawnFacingDirection()
	{
		vector transform[4];
		GetSpawnFacingReferenceSpace(transform);
		vector localFacing = NormalizeHorizontalFacing(m_vSpawnFacingDirection);
		return NormalizeHorizontalFacing(
			transform[0] * localFacing[0] + transform[2] * localFacing[2]
		);
	}

	int GetMaximumBatchSize()
	{
		return m_iMaximumBatchSize;
	}

	float GetBatchNeighborDistance()
	{
		return m_fBatchNeighborDistance;
	}

	protected vector NormalizeHorizontalFacing(vector direction)
	{
		direction[1] = 0;
		if (direction.Length() <= 0.001)
			return Vector(0, 0, 1);
		direction.Normalize();
		return direction;
	}

	// Share the same upright, unscaled frame between the property gizmo and
	// runtime facing. Parent scale or tilt must not distort the authored angle.
	protected void GetSpawnFacingReferenceSpace(out vector transform[4])
	{
		GetSpawnTransform(transform);
		vector forward = NormalizeHorizontalFacing(transform[2]);
		transform[0] = Vector(forward[2], 0, -forward[0]);
		transform[1] = Vector(0, 1, 0);
		transform[2] = forward;
	}

	bool TryBuildBinding(
		int authoringIndex,
		out VDEP_TeamSpawnRegionBinding binding,
		out string failureReason)
	{
		binding = null;
		failureReason = "";
		// Only the authority spawns. A client joins after the host retired the authored ship, so it never captures one.
		if ((UsesVehicleSurface() && !Replication.IsClient() && !m_bVehicleFrameCaptured && !FindAuthoredVehicle())
			|| ((m_bUsePolygonHeightRange || UsesVehicleSurface())
				&& (m_fFloorSearchAboveAndBelow <= 0 || m_fFloorSearchAboveAndBelow > 5)))
		{
			failureReason = "region_spawn_vehicle_surface_invalid";
			return false;
		}
		if (!VDEP_SpawnBatchMath.AreZoneSettingsValid(m_iMaximumBatchSize, m_fBatchNeighborDistance))
		{
			failureReason = "region_batch_settings_out_of_range";
			return false;
		}
		if (m_iPriority < 0 || m_iPriority > 10)
		{
			failureReason = "region_priority_out_of_range";
			return false;
		}

		VDEP_PlayAreaPolylineEntity playArea =
			new VDEP_PlayAreaPolylineEntity();
		playArea.ConfigureForEntity(this);
		// Entity names are editor labels only. The binding key is an internal,
		// deterministic structural key and never asks the author to coordinate a
		// second identity for this polygon.
		string regionKey = string.Format("region_%1", authoringIndex + 1);

		binding = new VDEP_TeamSpawnRegionBinding();
		binding.ConfigureForTests(
			regionKey,
			playArea,
			m_iPriority,
			m_bExclusive,
			m_eRoundStartUsage,
			m_eAllowedSpawns
		);
		binding.m_vFacingDirection = GetSpawnFacingDirection();
		binding.m_iMaximumBatchSize = m_iMaximumBatchSize;
		binding.m_fBatchNeighborDistance = m_fBatchNeighborDistance;
		binding.m_fMinimumForest = m_fMinimumForest;
		binding.m_fMinimumCity = m_fMinimumCity;
		binding.m_bMatchAnySoundMapFilter = m_bMatchAnySoundMapFilter;
		binding.m_fPreferredThreatDistance = m_fPreferredThreatDistance;
		binding.m_SourceEntity = this;
		return true;
	}

#ifdef WORKBENCH
	protected vector GetSpawnFacingPivot()
	{
		array<vector> points = {};
		GetPointsPositions(points);
		if (points.IsEmpty())
			return GetOrigin();
		vector transform[4];
		GetTransform(transform);
		return points[0].Multiply4(transform);
	}

	override bool _WB_GetKeySpaceMatrixWorld(
		BaseContainer src,
		string key,
		BaseContainerList ownerContainers,
		IEntity parent,
		out vector transformSpaceWorld[4])
	{
		if (key != "m_vSpawnFacingDirection")
		{
			return super._WB_GetKeySpaceMatrixWorld(
				src, key, ownerContainers, parent, transformSpaceWorld
			);
		}
		GetSpawnFacingReferenceSpace(transformSpaceWorld);
		transformSpaceWorld[3] = GetSpawnFacingPivot();
		return true;
	}

	override bool _WB_OnKeyChanged(
		BaseContainer src,
		string key,
		BaseContainerList ownerContainers,
		IEntity parent)
	{
		// Keep the native direction visualizer horizontal too. Correct only a
		// vertical edit, within the user's existing undoable property action.
		// The resulting Y=0 value makes the nested notification a no-op.
		vector direction;
		if (key == "m_vSpawnFacingDirection" && src && src.Get(key, direction)
			&& Math.AbsFloat(direction[1]) > 0.000001)
		{
			WorldEditorAPI api = _WB_GetEditorAPI();
			if (api && !api.UndoOrRedoIsRestoring())
			{
				direction = NormalizeHorizontalFacing(direction);
				api.SetVariableValue(src, null, key, direction.ToString(false));
			}
		}
		return super._WB_OnKeyChanged(src, key, ownerContainers, parent);
	}

	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return super._WB_GetAfterWorldUpdateSpecs(src)
			| EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_VISIBLE
			| EEntityFrameUpdateSpecs.CALL_WHEN_ENTITY_SELECTED;
	}

	protected void DrawWorkbenchHeightRange(IEntitySource source)
	{
		bool enabled;
		float distance;
		source.Get("m_bUsePolygonHeightRange", enabled);
		source.Get("m_fFloorSearchAboveAndBelow", distance);
		if ((!enabled && !UsesVehicleSurface()) || distance <= 0) return;
		array<vector> points = {};
		GetPointsPositions(points);
		if (points.Count() < 3) return;
		VDEP_SpawnSurface surface = VDEP_SpawnSurface.Capture(this, GetSpawnVehicle(), distance);
		array<vector> upper = {}, lower = {};
		foreach (vector point : points)
		{
			point = point.Multiply4(surface.m_Transform);
			if (!surface.ProjectOntoPlane(point, point)) return;
			// Floor traces run vertically, including when the polygon plane is tilted.
			vector bottom = point - vector.Up * distance;
			vector top = point + vector.Up * distance;
			lower.Insert(bottom);
			upper.Insert(top);
		}
		ShapeFlags flags = ShapeFlags.ONCE | ShapeFlags.NOZBUFFER;
		for (int i = 0; i < points.Count(); i++)
		{
			int next = (i + 1) % points.Count();
			Shape.CreateLine(0xFF44DDFF, flags, upper[i], upper[next], 2);
			Shape.CreateLine(Color.ORANGE, flags, lower[i], lower[next], 2);
			Shape.CreateLine(Color.WHITE, flags, lower[i], upper[i]);
		}
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		super._WB_AfterWorldUpdate(timeSlice);
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api || !api.IsEditMode()) return;
		IEntitySource source = api.EntityToSource(this);
		if (!source || !api.IsEntityVisible(source)
			|| !api.IsEntityLayerVisible(source.GetSubScene(), source.GetLayerID())) return;
		if (api.IsEntitySelected(source)) DrawWorkbenchHeightRange(source);
		vector pivot = GetSpawnFacingPivot();
		Shape facingArrow = Shape.CreateArrow(
			pivot,
			pivot + GetSpawnFacingDirection() * 4,
			0.35,
			Color.GREEN,
			ShapeFlags.ONCE | ShapeFlags.NOZBUFFER
		);
	}
#endif
}

[EntityEditorProps(category: "GameScripted/VoroDeploy/No-Spawn Areas", description: "Closed no-spawn polygon. Parent it directly beneath a registered arena root and choose whether it blocks general-random routes or every spawn route.", color: "255 215 40 255")]
class VDEP_NoSpawnRegionEntityClass : PolylineShapeEntityClass
{
}

class VDEP_NoSpawnRegionEntity : PolylineShapeEntity
{
	[Attribute("0", UIWidgets.ComboBox, "Disabled, general-random routes only, or all spawn routes. General-random blocking may overlap an explicitly routed friendly zone.", "", ParamEnumArray.FromEnum(VDEP_ENoSpawnAreaMode), category: "VoroDeploy/No-Spawn Area")]
	protected VDEP_ENoSpawnAreaMode m_eMode;

	bool IsActive()
	{
		return m_eMode != VDEP_ENoSpawnAreaMode.DISABLED;
	}

	bool TryBuildBinding(
		int authoringIndex,
		out VDEP_NoSpawnAreaBinding binding)
	{
		binding = null;
		if (!IsActive())
			return false;

		VDEP_PlayAreaPolylineEntity playArea =
			new VDEP_PlayAreaPolylineEntity();
		playArea.ConfigureForEntity(this);
		// Keep editor labels out of runtime identity for the same reason as team
		// spawn regions above.
		string areaKey = string.Format("no_spawn_%1", authoringIndex + 1);

		binding = new VDEP_NoSpawnAreaBinding();
		binding.ConfigureForTests(areaKey, playArea, m_eMode);
		return true;
	}

	bool ValidateAuthoring()
	{
		VDEP_NoSpawnAreaBinding binding;
		if (!TryBuildBinding(0, binding) || !binding || !binding.m_Area)
			return false;
		binding.m_Area.BeginQuery();
		return binding.m_Area.IsValid();
	}
}

[EntityEditorProps(category: "GameScripted/VoroDeploy/Spawn Pads", description: "Exact spawn transform. Parent it anywhere beneath a registered arena root; hierarchy is organizational and access is explicit.", color: "90 220 170 255", style: "box")]
class VDEP_SpawnPadEntityClass : GenericEntityClass
{
}

class VDEP_SpawnPadEntity : GenericEntity
{
	// Vehicle integrations supply a fresh surface for each exact-position check.
	VDEP_SpawnSurface CaptureSpawnSurface() { return null; }

	[Attribute("0", UIWidgets.CheckBox, "Enable this exact pad. Disabled template pads are ignored.", category: "VoroDeploy/Spawn Pad")]
	protected bool m_bEnabled;

	[Attribute("", UIWidgets.EditBox, "Stable key unique within the arena.", category: "VoroDeploy/Spawn Pad")]
	protected string m_sPadKey;

	[Attribute("0", UIWidgets.ComboBox, "Standard pad, designated round-start pad that remains reusable, or a pad used only at round start.", "", ParamEnumArray.FromEnum(VDEP_ERoundStartRegionUsage), category: "VoroDeploy/Spawn Pad")]
	protected VDEP_ERoundStartRegionUsage m_eRoundStartUsage;

	[Attribute("1", UIWidgets.CheckBox, "Allow every named team.", category: "VoroDeploy/Spawn Pad/Access")]
	protected bool m_bAllowAllNamedTeams;

	[Attribute("0", UIWidgets.CheckBox, "Allow teamless requests.", category: "VoroDeploy/Spawn Pad/Access")]
	protected bool m_bAllowTeamless;

	[Attribute(desc: "Named team keys allowed when Allow All Named Teams is disabled.", category: "VoroDeploy/Spawn Pad/Access")]
	protected ref array<string> m_aAllowedTeamKeys;

	bool IsEnabled()
	{
		return m_bEnabled;
	}

	// Derived authoring tools may share vehicle/access metadata without exposing
	// permanent exact positions to the spawn router.
	bool IsExactPadSource()
	{
		return true;
	}

	// A formation may expose several exact pads from one authored entity.
	bool TryBuildBindings(notnull array<ref VDEP_SpawnPadBinding> bindings, out string failureReason)
	{
		VDEP_SpawnPadBinding binding;
		if (!TryBuildBinding(binding, failureReason))
			return false;
		bindings.Insert(binding);
		return true;
	}

	bool TryBuildBinding(
		out VDEP_SpawnPadBinding binding,
		out string failureReason)
	{
		binding = null;
		failureReason = "";
		if (!m_bEnabled)
		{
			failureReason = "pad_disabled";
			return false;
		}
		if (m_sPadKey.IsEmpty())
		{
			failureReason = "pad_key_empty";
			return false;
		}

		// The world transform is required: GetTransform is relative to the parent,
		// and pads are authored beneath an arena root. Mixing a parent-space nose
		// with the world origin yields a facing that points back at the map
		// origin instead of where the pad was aimed.
		vector transform[4];
		GetWorldTransform(transform);
		vector origin = transform[3];
		vector facing = transform[2];
		binding = new VDEP_SpawnPadBinding();
		binding.ConfigureForTests(
			m_sPadKey,
			origin,
			facing,
			m_bAllowAllNamedTeams,
			m_bAllowTeamless,
			m_aAllowedTeamKeys,
			m_eRoundStartUsage
		);
		binding.m_SourceEntity = this;
		return true;
	}

#ifdef WORKBENCH
	// A pad carries no mesh, so it never counts as a visible entity and a
	// visibility-gated update never fires. Without this the facing arrow below is
	// simply never drawn.
	override int _WB_GetAfterWorldUpdateSpecs(IEntitySource src)
	{
		return EEntityFrameUpdateSpecs.CALL_ALWAYS;
	}

	protected bool IsWorkbenchPreviewVisible()
	{
		WorldEditorAPI api = _WB_GetEditorAPI();
		if (!api)
			return false;
		IEntitySource source = api.EntityToSource(this);
		return source && api.IsEntityVisible(source)
			&& api.IsEntityLayerVisible(source.GetSubScene(), source.GetLayerID());
	}

	override void _WB_AfterWorldUpdate(float timeSlice)
	{
		if (!IsWorkbenchPreviewVisible())
			return;

		vector transform[4];
		GetWorldTransform(transform);
		vector origin = transform[3];
		vector nose = origin + transform[2] * 4;
		Shape markerArrow = Shape.CreateArrow(
			origin,
			nose,
			0.35,
			Color.GREEN,
			ShapeFlags.ONCE | ShapeFlags.NOZBUFFER
		);
		super._WB_AfterWorldUpdate(timeSlice);
	}
#endif
}

class VDEP_TeamSpawnWorldAuthoring
{
	static bool Apply(
		BaseWorld world,
		notnull array<ref VDEP_SpawnArenaConfig> arenaConfigs,
		VDEP_SpawnArenaAuthoringSource authoringSource,
		out int authoredArenaCount,
		out int authoredBindingCount,
		out string failureReason)
	{
		authoredArenaCount = 0;
		authoredBindingCount = 0;
		failureReason = "";
		if (!world)
		{
			failureReason = "world_unavailable";
			return false;
		}

		ref VDEP_SpawnArenaAuthoringSource resolvedAuthoringSource =
			authoringSource;
		if (!resolvedAuthoringSource)
		{
			resolvedAuthoringSource =
				new VDEP_DefaultSpawnArenaAuthoringSource();
		}
		array<ref VDEP_SpawnArenaAuthoringRoot> arenaRoots = {};
		resolvedAuthoringSource.Collect(world, arenaRoots);
		array<IEntity> arenaRootEntities = {};
		foreach (VDEP_SpawnArenaAuthoringRoot candidateRoot : arenaRoots)
		{
			if (!candidateRoot || !candidateRoot.m_Entity
				|| candidateRoot.m_Entity.IsDeleted()
				|| candidateRoot.m_sArenaKey.IsEmpty())
			{
				continue;
			}
			if (arenaRootEntities.Contains(candidateRoot.m_Entity))
			{
				failureReason = "duplicate_world_authoring_root_entity";
				return false;
			}
			arenaRootEntities.Insert(candidateRoot.m_Entity);
		}
		array<string> authoredArenaKeys = {};
		array<string> authoredBindingArenaKeys = {};
		foreach (VDEP_SpawnArenaAuthoringRoot arenaRoot : arenaRoots)
		{
			if (!arenaRoot || !arenaRoot.m_Entity
				|| arenaRoot.m_Entity.IsDeleted()
				|| arenaRoot.m_sArenaKey.IsEmpty())
			{
				continue;
			}
			IEntity arenaEntity = arenaRoot.m_Entity;

			string arenaKey = arenaRoot.m_sArenaKey;
			array<VDEP_TeamSpawnGroupEntity> enabledGroups = {};
			array<VDEP_NoSpawnRegionEntity> enabledNoSpawnRegions = {};
			array<VDEP_SpawnPadEntity> enabledPads = {};
			string descendantFailure;
			if (!arenaRoot.m_bIgnoreScannedDescendants
				&& !CollectSemanticDescendants(
				arenaEntity,
				arenaRootEntities,
				enabledGroups,
				enabledNoSpawnRegions,
				enabledPads,
				descendantFailure
			))
			{
				failureReason = string.Format(
					"group_affiliation_invalid:%1:%2",
					arenaKey,
					descendantFailure
				);
				return false;
			}
			if (authoredArenaKeys.Contains(arenaKey))
			{
				failureReason = string.Format(
					"duplicate_world_authored_arena:%1",
					arenaKey
				);
				return false;
			}

			VDEP_SpawnArenaConfig arena = FindArena(arenaConfigs, arenaKey);
			if (!arena)
			{
				arena = new VDEP_SpawnArenaConfig();
				arena.m_sArenaKey = arenaKey;
				// The class default lives in the attribute string, which a plain
				// construction never reads. This is the boundary buffer authored
				// arenas get in the editor.
				arena.m_fOverallBoundaryBuffer = 3;
				arena.m_sDiagnosticLabel = string.Format(
					"World-authored spawn constraints for %1",
					arenaKey
				);
				arenaConfigs.Insert(arena);
			}
			bool hasTeamlessAreaOverride =
				arenaRoot.m_TeamlessAreaOverride != null;
			bool hasBindingOverrides =
				arenaRoot.m_aTeamBindingOverrides != null;
			if (hasBindingOverrides && !enabledGroups.IsEmpty())
			{
				failureReason = string.Format(
					"mixed_override_and_world_groups:%1",
					arenaKey
				);
				return false;
			}
			if (arenaRoot.m_aNoSpawnOverrides
				&& !enabledNoSpawnRegions.IsEmpty())
			{
				failureReason = string.Format(
					"mixed_override_and_world_no_spawn_areas:%1",
					arenaKey
				);
				return false;
			}
			if ((!enabledGroups.IsEmpty() || hasTeamlessAreaOverride
				|| hasBindingOverrides)
				&& arena.m_aTeamBindings
				&& !arena.m_aTeamBindings.IsEmpty())
			{
				failureReason = string.Format(
					"mixed_inline_and_world_bindings:%1",
					arenaKey
				);
				return false;
			}
			if (!enabledNoSpawnRegions.IsEmpty()
				&& arena.m_aNoSpawnAreas
				&& !arena.m_aNoSpawnAreas.IsEmpty())
			{
				failureReason = string.Format(
					"mixed_inline_and_world_no_spawn_areas:%1",
					arenaKey
				);
				return false;
			}
			if (!enabledPads.IsEmpty() && arena.m_aPads
				&& !arena.m_aPads.IsEmpty())
			{
				failureReason = string.Format(
					"mixed_inline_and_world_pads:%1",
					arenaKey
				);
				return false;
			}
			if (arenaRoot.m_OverallAreaOverride)
			{
				if (arena.m_OverallAreaOverride)
				{
					failureReason = string.Format(
						"mixed_inline_and_world_overall_area:%1",
						arenaKey
					);
					return false;
				}
				arena.m_OverallAreaOverride =
					arenaRoot.m_OverallAreaOverride;
			}
			if (arenaRoot.m_BatchPolicy)
				arena.m_BatchPolicy = arenaRoot.m_BatchPolicy.CreateCopy();

			if (!enabledGroups.IsEmpty() || hasTeamlessAreaOverride
				|| hasBindingOverrides)
			{
				arena.m_aTeamBindings = {};
				array<string> affiliationKeys = {};
				foreach (VDEP_TeamSpawnGroupEntity enabledGroup : enabledGroups)
				{
					string teamKey = enabledGroup.GetTeamKey();
					VDEP_ESpawnAffiliation affiliation =
						enabledGroup.GetAffiliation();
					if (affiliation == VDEP_ESpawnAffiliation.NAMED_TEAM
						&& teamKey.IsEmpty())
					{
						failureReason = string.Format(
							"enabled_group_team_key_empty:%1:%2",
							arenaKey,
							enabledGroup.GetName()
						);
						return false;
					}
					string affiliationKey = string.Format(
						"%1:%2",
						affiliation,
						teamKey
					);
					if (affiliationKeys.Contains(affiliationKey))
					{
						failureReason = string.Format(
							"duplicate_team_group:%1:%2",
							arenaKey,
							teamKey
						);
						return false;
					}

					VDEP_TeamSpawnAreaBinding binding;
					string bindingFailure;
					if (!enabledGroup.TryBuildBinding(binding, bindingFailure))
					{
						failureReason = string.Format(
							"group_invalid:%1:%2:%3",
							arenaKey,
							enabledGroup.GetName(),
							bindingFailure
						);
						return false;
					}

					affiliationKeys.Insert(affiliationKey);
					arena.m_aTeamBindings.Insert(binding);
					authoredBindingCount++;
				}

				if (hasTeamlessAreaOverride)
				{
					string teamlessKey = string.Format(
						"%1:",
						VDEP_ESpawnAffiliation.TEAMLESS
					);
					if (affiliationKeys.Contains(teamlessKey))
					{
						failureReason = string.Format(
							"duplicate_teamless_group:%1",
							arenaKey
						);
						return false;
					}
					VDEP_TeamSpawnRegionBinding teamlessRegion =
						new VDEP_TeamSpawnRegionBinding();
					teamlessRegion.ConfigureForTests(
						"teamless_region",
						arenaRoot.m_TeamlessAreaOverride
					);
					array<ref VDEP_TeamSpawnRegionBinding> teamlessRegions = {};
					teamlessRegions.Insert(teamlessRegion);
					VDEP_TeamSpawnAreaBinding teamlessBinding =
						new VDEP_TeamSpawnAreaBinding();
					teamlessBinding.ConfigureTeamlessForTests(teamlessRegions);
					arena.m_aTeamBindings.Insert(teamlessBinding);
					affiliationKeys.Insert(teamlessKey);
					authoredBindingCount++;
				}

				if (hasBindingOverrides)
				{
					foreach (VDEP_TeamSpawnAreaBinding overrideBinding :
						arenaRoot.m_aTeamBindingOverrides)
					{
						if (!overrideBinding)
						{
							failureReason = string.Format(
								"override_binding_missing:%1",
								arenaKey
							);
							return false;
						}
						string overrideTeamKey = overrideBinding.m_sTeamKey;
						VDEP_ESpawnAffiliation overrideAffiliation =
							overrideBinding.m_eAffiliation;
						if (overrideAffiliation
							== VDEP_ESpawnAffiliation.NAMED_TEAM)
						{
							if (overrideTeamKey.IsEmpty())
							{
								failureReason = string.Format(
									"override_binding_team_key_empty:%1",
									arenaKey
								);
								return false;
							}
						}
						else if (overrideAffiliation
							== VDEP_ESpawnAffiliation.TEAMLESS)
						{
							if (!overrideTeamKey.IsEmpty())
							{
								failureReason = string.Format(
									"override_binding_teamless_key_must_be_empty:%1",
									arenaKey
								);
								return false;
							}
						}
						else
						{
							failureReason = string.Format(
								"override_binding_affiliation_invalid:%1",
								arenaKey
							);
							return false;
						}
						if (!overrideBinding.m_aRegions
							|| overrideBinding.m_aRegions.IsEmpty())
						{
							failureReason = string.Format(
								"override_binding_no_regions:%1:%2",
								arenaKey,
								overrideTeamKey
							);
							return false;
						}
						string overrideAffiliationKey = string.Format(
							"%1:%2",
							overrideAffiliation,
							overrideTeamKey
						);
						if (affiliationKeys.Contains(overrideAffiliationKey))
						{
							failureReason = string.Format(
								"duplicate_team_group:%1:%2",
								arenaKey,
								overrideTeamKey
							);
							return false;
						}

						affiliationKeys.Insert(overrideAffiliationKey);
						arena.m_aTeamBindings.Insert(overrideBinding);
						authoredBindingCount++;
					}
				}

				arena.m_ePolicy = VDEP_ETeamSpawnAreaPolicy.USE_WHEN_BOUND;
				if (!arena.m_aTeamBindings.IsEmpty())
					authoredBindingArenaKeys.Insert(arenaKey);
			}

			if (!enabledNoSpawnRegions.IsEmpty())
			{
				arena.m_aNoSpawnAreas = {};
				foreach (int noSpawnIndex, VDEP_NoSpawnRegionEntity enabledNoSpawnRegion : enabledNoSpawnRegions)
				{
					VDEP_NoSpawnAreaBinding noSpawnBinding;
					if (!enabledNoSpawnRegion.TryBuildBinding(
						noSpawnIndex,
						noSpawnBinding))
					{
						failureReason = string.Format(
							"no_spawn_region_invalid:%1:%2",
							arenaKey,
							enabledNoSpawnRegion.GetName()
						);
						return false;
					}
					arena.m_aNoSpawnAreas.Insert(noSpawnBinding);
				}
			}

			if (arenaRoot.m_aNoSpawnOverrides)
			{
				if (arena.m_aNoSpawnAreas
					&& !arena.m_aNoSpawnAreas.IsEmpty())
				{
					failureReason = string.Format(
						"mixed_inline_and_world_no_spawn_areas:%1",
						arenaKey
					);
					return false;
				}
				arena.m_aNoSpawnAreas = {};
				foreach (VDEP_NoSpawnAreaBinding overrideNoSpawn :
					arenaRoot.m_aNoSpawnOverrides)
				{
					if (!overrideNoSpawn || !overrideNoSpawn.m_Area)
					{
						failureReason = string.Format(
							"override_no_spawn_invalid:%1",
							arenaKey
						);
						return false;
					}
					arena.m_aNoSpawnAreas.Insert(overrideNoSpawn);
				}
			}

			if (!enabledPads.IsEmpty())
			{
				arena.m_aPads = {};
				array<string> padKeys = {};
				foreach (VDEP_SpawnPadEntity enabledPad : enabledPads)
				{
					array<ref VDEP_SpawnPadBinding> bindings = {};
					string padFailure;
					if (!enabledPad.TryBuildBindings(bindings, padFailure) || bindings.IsEmpty())
					{
						failureReason = string.Format(
							"pad_invalid:%1:%2:%3",
							arenaKey,
							enabledPad.GetName(),
							padFailure
						);
						return false;
					}
					foreach (VDEP_SpawnPadBinding padBinding : bindings)
					{
						if (!padBinding || padKeys.Contains(padBinding.m_sPadKey))
						{
							failureReason = "pad_duplicate_or_missing:" + arenaKey + ":" + enabledPad.GetName();
							return false;
						}
						padKeys.Insert(padBinding.m_sPadKey);
						arena.m_aPads.Insert(padBinding);
					}
				}
			}

			authoredArenaKeys.Insert(arenaKey);
			authoredArenaCount++;
		}

		foreach (VDEP_SpawnArenaConfig requiredArena : arenaConfigs)
		{
			if (requiredArena
				&& requiredArena.m_bRequireWorldAuthoredTeamSpawnAreas
				&& !authoredBindingArenaKeys.Contains(requiredArena.m_sArenaKey))
			{
				failureReason = string.Format(
					"required_world_bindings_missing:%1",
					requiredArena.m_sArenaKey
				);
				return false;
			}
		}

		return true;
	}

	protected static VDEP_SpawnArenaConfig FindArena(
		notnull array<ref VDEP_SpawnArenaConfig> arenaConfigs,
		string arenaKey)
	{
		foreach (VDEP_SpawnArenaConfig arena : arenaConfigs)
		{
			if (arena && arena.m_sArenaKey == arenaKey)
				return arena;
		}
		return null;
	}

	protected static bool CollectSemanticDescendants(
		IEntity parent,
		notnull array<IEntity> arenaRootEntities,
		notnull array<VDEP_TeamSpawnGroupEntity> enabledGroups,
		notnull array<VDEP_NoSpawnRegionEntity> enabledNoSpawnRegions,
		notnull array<VDEP_SpawnPadEntity> enabledPads,
		out string failureReason)
	{
		failureReason = "";
		if (!parent)
			return true;
		IEntity child = parent.GetChildren();
		while (child)
		{
			// A nested registered/custom source root owns its own semantic subtree.
			// Do not publish its groups and exclusions through the parent arena too.
			if (arenaRootEntities.Contains(child))
			{
				child = child.GetSibling();
				continue;
			}
			VDEP_TeamSpawnGroupEntity group =
				VDEP_TeamSpawnGroupEntity.Cast(child);
			if (group)
			{
				string groupFailure;
				if (!group.ValidateAffiliationContract(groupFailure))
				{
					failureReason = string.Format(
						"%1:%2",
						group.GetName(),
						groupFailure
					);
					return false;
				}
				if (group.IsEnabled())
					enabledGroups.Insert(group);
			}
			VDEP_NoSpawnRegionEntity noSpawnRegion =
				VDEP_NoSpawnRegionEntity.Cast(child);
			if (noSpawnRegion && noSpawnRegion.IsActive())
				enabledNoSpawnRegions.Insert(noSpawnRegion);
			VDEP_SpawnPadEntity pad = VDEP_SpawnPadEntity.Cast(child);
			if (pad && pad.IsEnabled() && pad.IsExactPadSource())
				enabledPads.Insert(pad);
			if (!CollectSemanticDescendants(
				child,
				arenaRootEntities,
				enabledGroups,
				enabledNoSpawnRegions,
				enabledPads,
				failureReason
			))
			{
				return false;
			}
			child = child.GetSibling();
		}
		return true;
	}
}
