#ifdef WORKBENCH
class CBM_DeckEditorLoad
{
	IEntitySource source;
	vector pose[4];
}

modded class CBM_DeckColliderComponent
{
	protected vector m_EditorPose[4];
	protected WorldEditorAPI m_EditorAPI;
	protected IEntitySource m_EditorShip;
	protected ref array<ref CBM_DeckEditorLoad> m_EditorLoads = {};

	void RememberEditorPose(vector pose[4])
	{
		Math3D.MatrixCopy(pose, m_EditorPose);
	}

	protected bool CollectEditorLoad(IEntity entity)
	{
		vector pose[4];
		entity.GetWorldTransform(pose);
		VDEP_TeamSpawnRegionEntity zone = VDEP_TeamSpawnRegionEntity.Cast(entity);
		if (zone)
		{
			if (VDEP_SpawnSurface.FindParentVehicle(zone.GetParent()) || zone.GetSpawnVehicle() != GetOwner()) return true;
		}
		else
		{
			if (!CBM_DeckPlacement.IsPlaceable(entity, true)) return true;
			vector mins, maxs;
			CBM_DeckPlacement.Bounds(entity, mins, maxs);
			vector feet = (pose[3] + pose[1] * mins[1]).InvMultiply4(m_EditorPose);
			bool onDeck;
			foreach (CBM_DeckColliderBox box : m_aBoxes)
			{
				if (!box) continue;
				vector frame[4];
				Math3D.AnglesToMatrix(box.m_vAngles, frame);
				frame[3] = box.m_vCenter;
				vector point = feet.InvMultiply4(frame);
				if (Math.AbsFloat(point[0]) > box.m_vSize[0] * 0.5 || Math.AbsFloat(point[2]) > box.m_vSize[2] * 0.5) continue;
				if (Math.AbsFloat(point[1] - box.m_vSize[1] * 0.5) > SnapDistance()) continue;
				onDeck = true;
				break;
			}
			if (!onDeck) return true;
		}
		IEntitySource source = m_EditorAPI.EntityToSource(entity);
		if (!source || m_EditorAPI.IsEntitySelected(source)) return true;
		// The ship's own children already follow it through their relative coords.
		for (IEntitySource parent = source.GetParent(); parent; parent = parent.GetParent())
		{
			if (parent == m_EditorShip) return true;
		}
		CBM_DeckEditorLoad load = new CBM_DeckEditorLoad();
		load.source = source;
		Math3D.MatrixInvMultiply4(m_EditorPose, pose, load.pose);
		m_EditorLoads.Insert(load);
		return true;
	}

	void MoveEditorLoads(WorldEditorAPI api, IEntitySource source)
	{
		vector angles, position, current[4];
		float scale = 1;
		source.Get("angles", angles);
		source.Get("coords", position);
		source.Get("scale", scale);
		// Entity source angles are pitch/yaw/roll; Math3D uses yaw/pitch/roll.
		Math3D.AnglesToMatrix(Vector(angles[1], angles[0], angles[2]), current);
		for (int axis = 0; axis < 3; axis++) current[axis] = current[axis] * scale;
		current[3] = position;
		IEntity parent = api.SourceToEntity(source.GetParent());
		if (parent)
		{
			vector parentPose[4], local[4];
			parent.GetWorldTransform(parentPose);
			Math3D.MatrixCopy(current, local);
			Math3D.MatrixMultiply4(parentPose, local, current);
		}
		if (AllowsPlacement() && m_aBoxes && api.IsEntitySelected(source) && api.IsDoingEditAction() && !api.UndoOrRedoIsRestoring())
		{
			vector mins, maxs;
			GetOwner().GetBounds(mins, maxs);
			float radius = Math.Max(mins.Length(), maxs.Length()) * m_EditorPose[0].Length();
			m_EditorAPI = api;
			m_EditorShip = source;
			GetOwner().GetWorld().QueryEntitiesBySphere(m_EditorPose[3], radius, CollectEditorLoad, null, EQueryEntitiesFlags.ALL);
			m_EditorAPI = null;
			m_EditorShip = null;
		}
		// Capture all sources before edits recreate the placed entities.
		Math3D.MatrixCopy(current, m_EditorPose);
		foreach (CBM_DeckEditorLoad load : m_EditorLoads)
		{
			IEntity entity = api.SourceToEntity(load.source);
			if (!entity) continue;
			vector world[4], authored[4];
			Math3D.MatrixMultiply4(current, load.pose, world);
			Math3D.MatrixCopy(world, authored);
			// Authored folders can differ from the vehicle's runtime parent.
			IEntity loadParent = api.SourceToEntity(load.source.GetParent());
			if (loadParent)
			{
				vector loadParentPose[4];
				loadParent.GetWorldTransform(loadParentPose);
				Math3D.MatrixInvMultiply4(loadParentPose, world, authored);
			}
			api.BeginEditSequence(load.source);
			api.SetVariableValue(load.source, null, "coords", authored[3].ToString(false));
			vector rotation = Math3D.MatrixToAngles(authored);
			api.SetVariableValue(load.source, null, "angles", Vector(rotation[1], rotation[0], rotation[2]).ToString(false));
			api.EndEditSequence(load.source);
		}
		m_EditorLoads.Clear();
	}
}

//! Transform callbacks also cover ordinary drag/rotate placement and prefab drops.
//! The editor owns the source transaction and undo; never modify runtime hierarchy here.
class CBM_DeckWorkbenchPlacement
{
	static void Adjust(WorldEditorAPI api, IEntitySource src, vector mat[4], bool creating = false)
	{
		if (!api || api.UndoOrRedoIsRestoring())
			return;
		// Source-property edits recreate entities too; only actual drops snap on creation.
		if (creating && !api.IsCreatingEntityInWindow())
			return;
		if (!api.IsCreatingEntityInWindow() && !(api.IsDoingEditAction() && api.IsEntitySelected(src)))
			return;
		IEntity entity = api.SourceToEntity(src);
		VDEP_TeamSpawnRegionEntity zone = VDEP_TeamSpawnRegionEntity.Cast(entity);
		if (zone)
		{
			if (!ResolveZone(api, src, zone, mat, creating)) return;
		}
		else if (!CBM_DeckPlacement.IsPlaceable(entity, true) || !Resolve(entity, mat))
			return;
		if (creating)
		{
			// A new entity's authored pose is captured by the editor's creation transaction.
			vector authored[4];
			Math3D.MatrixCopy(mat, authored);
			IEntity parent = api.SourceToEntity(src.GetParent());
			if (parent)
			{
				for (int axis = 0; axis < 3; axis++)
					authored[axis] = parent.VectorToLocal(mat[axis]);
				authored[3] = parent.CoordToLocal(mat[3]);
			}
			src.Set("coords", authored[3]);
			vector rotation = Math3D.MatrixToAngles(authored);
			src.Set("angles", Vector(rotation[1], rotation[0], rotation[2]));
		}
	}

	protected static bool ResolveZone(WorldEditorAPI api, IEntitySource src, VDEP_TeamSpawnRegionEntity zone, vector mat[4], bool creating)
	{
		array<vector> points = {};
		zone.GetPointsPositions(points);
		vector anchor;
		if (!points.IsEmpty()) anchor = points[0];
		vector point, normal;
		CBM_DeckColliderComponent deck = CBM_DeckPlacement.Surface(zone.GetWorld(), anchor.Multiply4(mat), 2, point, normal);
		Vehicle parentShip = VDEP_SpawnSurface.FindParentVehicle(zone.GetParent());
		if (!deck || (!parentShip && deck.GetOwner().GetName().IsEmpty())
			|| (parentShip && parentShip != deck.GetOwner())
			|| vector.Distance(anchor.Multiply4(mat), point) > deck.SnapDistance()) return false;
		CBM_DeckPlacement.Align(mat, normal, false);
		mat[3] = point + normal * 0.025 - anchor.Multiply3(mat);
		string shipName = deck.GetOwner().GetName();
		if (parentShip) shipName = "";
		if (creating)
			src.Set("m_sSpawnVehicleName", shipName);
		else if (zone.GetSpawnVehicleName() != shipName)
			api.SetVariableValue(src, null, "m_sSpawnVehicleName", shipName);
		return true;
	}

	static bool Resolve(IEntity entity, vector mat[4])
	{
		vector pose[4], mins, maxs, point, normal;
		Math3D.MatrixCopy(mat, pose);
		CBM_DeckPlacement.Bounds(entity, mins, maxs);
		CBM_DeckColliderComponent near = CBM_DeckPlacement.Surface(entity.GetWorld(), pose[3] + pose[1] * mins[1], 2, point, normal);
		if (!near || !CBM_DeckPlacement.Resolve(entity.GetWorld(), pose, mins, maxs, ChimeraCharacter.Cast(entity) != null, near.SnapDistance(), entity))
			return false;
		Math3D.MatrixCopy(pose, mat);
		return true;
	}
}

modded class VehicleClass
{
	static override bool _WB_OnKeyChanged(WorldEditorAPI api, IEntitySource src, string key, BaseContainerList ownerContainers, IEntitySource parent)
	{
		bool handled = super._WB_OnKeyChanged(api, src, key, ownerContainers, parent);
		if (key != "angles" && key != "coords") return handled;
		IEntity vehicle = api.SourceToEntity(src);
		if (!vehicle) return handled;
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(vehicle.FindComponent(CBM_DeckColliderComponent));
		if (deck) deck.MoveEditorLoads(api, src);
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(vehicle.FindComponent(CBM_HelmComponent));
		if (helm) helm.PreserveNavigationTransform(api, src);
		return handled;
	}

	static override void _WB_OnInit(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_OnInit(api, src, mat);
		CBM_DeckWorkbenchPlacement.Adjust(api, src, mat, true);
		IEntity vehicle = api.SourceToEntity(src);
		if (!vehicle) return;
		CBM_DeckColliderComponent deck = CBM_DeckColliderComponent.Cast(vehicle.FindComponent(CBM_DeckColliderComponent));
		if (deck) deck.RememberEditorPose(mat);
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(vehicle.FindComponent(CBM_HelmComponent));
		if (helm) helm.RememberNavigationTransform(src);
	}

	static override void _WB_SetTransform(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_SetTransform(api, src, mat);
		CBM_DeckWorkbenchPlacement.Adjust(api, src, mat);
	}
}

modded class SCR_ChimeraCharacterClass
{
	static override void _WB_OnInit(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_OnInit(api, src, mat);
		CBM_DeckWorkbenchPlacement.Adjust(api, src, mat, true);
	}

	static override void _WB_SetTransform(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_SetTransform(api, src, mat);
		CBM_DeckWorkbenchPlacement.Adjust(api, src, mat);
	}
}

modded class VDEP_TeamSpawnRegionEntityClass
{
	static override void _WB_OnInit(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_OnInit(api, src, mat);
		CBM_DeckWorkbenchPlacement.Adjust(api, src, mat, true);
	}

	static override void _WB_SetTransform(WorldEditorAPI api, IEntitySource src, inout vector mat[4])
	{
		super._WB_SetTransform(api, src, mat);
		CBM_DeckWorkbenchPlacement.Adjust(api, src, mat);
	}
}
#endif
