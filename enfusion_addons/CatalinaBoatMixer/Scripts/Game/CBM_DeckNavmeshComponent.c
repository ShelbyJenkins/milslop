[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Keeps the ship in the soldier navmesh while it is stopped near AI, so they can walk aboard. Its colliders need Navmesh layers.")]
class CBM_DeckNavmeshComponentClass : ScriptComponentClass
{
}

// The world's navmesh is baked without vehicles. While the ship is stopped near AI, this rebuilds the soldier
// navmesh under it; once the ship gets under way or is deleted, it rebuilds the spot the ship left.
class CBM_DeckNavmeshComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Log detailed runtime events for diagnostics.", category: "Debug")]
	protected bool m_bDebugLogging;

	[Attribute("1", UIWidgets.EditBox, "Above this horizontal speed the ship is under way: its navmesh is no longer rebuilt, and the spot it left is cleared once the ship is clear of it, in metres per second.", "0.1 5 0.1")]
	protected float m_fMaximumSpeed;

	// Compare with the last requested build, not the previous check, so small motion accumulates without chatter.
	static const float REBUILD_DISTANCE = 5;
	static const float REBUILD_ANGLE = 2;
	static const float REBUILD_SECONDS = 60;
	// Soldier navmesh tiles are 24 m; sampling every 12 m reaches each tile under an area.
	static const float TILE_STEP = 12;

	protected NavmeshWorldComponent m_Navmesh;
	protected ref array<ref Tuple2<vector, vector>> m_aBuiltAreas = {};
	protected ref array<bool> m_aBuiltRoads = {};
	protected vector m_vBuiltPosition;
	protected float m_aBuiltRotation[4];
	protected bool m_bValidated;
	protected bool m_bBuilt;
	protected bool m_bTilesChanged;
	protected ref array<vector> m_aBuiltLoadedTiles = {};
	protected float m_fNextRebuildCheck;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient()) return;
		GetGame().GetCallqueue().CallLater(Check, 1000, true);
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(Check);
		// As base-game deletions do, rebuild after the ship is gone so the rebuild cannot take it in again.
		if (m_bBuilt) GetGame().GetCallqueue().CallLater(ClearAreas, 1000, false, m_aBuiltAreas, m_aBuiltRoads, m_bDebugLogging);
		super.OnDelete(owner);
	}

	protected void Check()
	{
		IEntity owner = GetOwner();
		SCR_AIWorld aiWorld = SCR_AIWorld.Cast(GetGame().GetAIWorld());
		if (!m_bValidated && !Validate(owner, aiWorld)) return;
		Physics physics = owner.GetPhysics();
		if (!aiWorld || !physics) return;
		vector velocity = physics.GetVelocity();
		velocity[1] = 0;
		if (velocity.Length() > m_fMaximumSpeed)
		{
			if (m_bBuilt) ClearWhenLeft(owner, aiWorld);
			return;
		}
		// Newly streamed tiles load from the world's navmesh file, without the ship.
		if (m_bBuilt)
		{
			if (CountLoadedTiles(m_aBuiltAreas) != m_aBuiltLoadedTiles.Count()) m_bTilesChanged = true;
			foreach (vector position : m_aBuiltLoadedTiles)
			{
				if (!m_Navmesh.IsTileLoaded(position)) m_bTilesChanged = true;
			}
		}
		// Parked decks can wait between refresh checks; first builds and departure cleanup do not wait.
		float now = owner.GetWorld().GetWorldTime() / 1000;
		if (m_bBuilt && now < m_fNextRebuildCheck) return;
		m_fNextRebuildCheck = now + REBUILD_SECONDS;
		vector transform[4];
		owner.GetWorldTransform(transform);
		float rotation[4];
		Math3D.MatrixToQuat(transform, rotation);
		if (m_bBuilt && !m_bTilesChanged
			&& vector.Distance(transform[3], m_vBuiltPosition) <= REBUILD_DISTANCE
			&& Math3D.QuatAngle(rotation, m_aBuiltRotation) * Math.RAD2DEG <= REBUILD_ANGLE) return;
		vector mins, maxs;
		owner.GetWorldBounds(mins, maxs);
		array<ref Tuple2<vector, vector>> footprint = {};
		footprint.Insert(new Tuple2<vector, vector>(mins, maxs));
		// Soldier tiles stream in around AI, so with none loaded under the ship no AI is near enough to walk aboard.
		if (CountLoadedTiles(footprint) == 0) return;
		array<ref Tuple2<vector, vector>> areas = {};
		array<bool> roads = {};
		aiWorld.GetNavmeshRebuildAreas(owner, areas, roads);
		// Rebuild streamed tiles only; sea tiles absent from the baked file need no load request.
		array<vector> loadedTiles = {};
		if (CountLoadedTiles(areas, loadedTiles) == 0) return;
		string reason = "first";
		if (m_bTilesChanged) reason = "tiles_reloaded";
		else if (m_bBuilt) reason = "moved";
		// The previous areas clear the deck where it last lay.
		array<ref Tuple2<vector, vector>> request = {};
		array<bool> requestRoads = {};
		AppendAreas(m_aBuiltAreas, m_aBuiltRoads, request, requestRoads);
		AppendAreas(areas, roads, request, requestRoads);
		aiWorld.RequestNavmeshRebuildAreas(request, requestRoads);
		m_aBuiltAreas = areas;
		m_aBuiltRoads = roads;
		m_vBuiltPosition = transform[3];
		Math3D.QuatCopy(rotation, m_aBuiltRotation);
		m_bBuilt = true;
		m_bTilesChanged = false;
		m_aBuiltLoadedTiles = loadedTiles;
		if (m_bDebugLogging)
			PrintFormat("CBM_DECK_NAVMESH event=rebuilt reason=%1 ship=%2 areas=%3", reason, owner.GetID(), request.Count(), level: LogLevel.DEBUG);
	}

	// A world without a soldier navmesh cannot use the component; a ship without navmesh colliders is a broken prefab.
	protected bool Validate(IEntity owner, SCR_AIWorld aiWorld)
	{
		m_bValidated = true;
		string ship = owner.GetName();
		EntityPrefabData data = owner.GetPrefabData();
		if (data) ship = data.GetPrefabName();
		if (aiWorld) m_Navmesh = aiWorld.GetNavmeshWorldComponent("Soldiers");
		if (!m_Navmesh)
		{
			Print("CBM_DeckNavmesh: this world has no soldier navmesh, so AI cannot walk aboard " + ship, LogLevel.WARNING);
			GetGame().GetCallqueue().Remove(Check);
			return false;
		}
		array<ref Tuple2<vector, vector>> areas = {};
		array<bool> roads = {};
		aiWorld.GetNavmeshRebuildAreas(owner, areas, roads);
		if (!areas.IsEmpty()) return true;
		Print("CBM_DeckNavmesh: " + ship + " has no colliders on Navmesh layers", LogLevel.ERROR);
		GetGame().GetCallqueue().Remove(Check);
		return false;
	}

	// Under way, the navmesh keeps the ship where it last stopped until that spot is rebuilt without it.
	protected void ClearWhenLeft(IEntity owner, SCR_AIWorld aiWorld)
	{
		vector mins, maxs;
		owner.GetWorldBounds(mins, maxs);
		foreach (Tuple2<vector, vector> area : m_aBuiltAreas)
		{
			vector areaMins = area.param1;
			vector areaMaxs = area.param2;
			if (mins[0] < areaMaxs[0] && maxs[0] > areaMins[0] && mins[2] < areaMaxs[2] && maxs[2] > areaMins[2]) return;
		}
		aiWorld.RequestNavmeshRebuildAreas(m_aBuiltAreas, m_aBuiltRoads);
		m_aBuiltAreas = {};
		m_aBuiltRoads = {};
		m_bBuilt = false;
		m_bTilesChanged = false;
		m_aBuiltLoadedTiles.Clear();
		if (m_bDebugLogging)
			PrintFormat("CBM_DECK_NAVMESH event=cleared reason=left ship=%1", owner.GetID(), level: LogLevel.DEBUG);
	}

	protected static void ClearAreas(array<ref Tuple2<vector, vector>> areas, array<bool> roads, bool debugLogging)
	{
		SCR_AIWorld aiWorld = SCR_AIWorld.Cast(GetGame().GetAIWorld());
		if (SCR_Global.IsEditMode() || !aiWorld) return;
		aiWorld.RequestNavmeshRebuildAreas(areas, roads);
		if (debugLogging)
			Print("CBM_DECK_NAVMESH event=cleared reason=deleted", LogLevel.DEBUG);
	}

	// Counts the soldier tile samples already streamed around nearby AI.
	protected int CountLoadedTiles(notnull array<ref Tuple2<vector, vector>> areas, array<vector> loadedTiles = null)
	{
		int loaded;
		foreach (Tuple2<vector, vector> area : areas)
		{
			vector areaMins = area.param1;
			vector areaMaxs = area.param2;
			for (float x = areaMins[0]; x < areaMaxs[0] + TILE_STEP; x += TILE_STEP)
			{
				for (float z = areaMins[2]; z < areaMaxs[2] + TILE_STEP; z += TILE_STEP)
				{
					vector position = Vector(Math.Min(x, areaMaxs[0]), areaMins[1], Math.Min(z, areaMaxs[2]));
					if (m_Navmesh.IsTileLoaded(position))
					{
						loaded++;
						if (loadedTiles) loadedTiles.Insert(position);
					}
				}
			}
		}
		return loaded;
	}

	protected static void AppendAreas(array<ref Tuple2<vector, vector>> areas, array<bool> roads,
		notnull array<ref Tuple2<vector, vector>> outAreas, notnull array<bool> outRoads)
	{
		foreach (int index, Tuple2<vector, vector> area : areas)
		{
			outAreas.Insert(new Tuple2<vector, vector>(area.param1, area.param2));
			outRoads.Insert(roads[index]);
		}
	}
}
