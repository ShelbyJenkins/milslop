//! Retail builds read an ocean's waves only when they build it. A spawned world entity applies its ocean and every other
//! setting it carries to the world, so a rebuild spawns two copies of the world's world entity: one without an ocean
//! destroys the simulation, and one with the given materials builds a new one from their current values.
class NS_OceanRebuild
{
	// Carries no settings of its own. A rebuilt shore loads the shore map of the sub-scene that the entity ID's top three
	// bits pick, so they stay 0: the root world, which holds the world entity.
	protected static const ResourceName PREFAB = "{E6FD6CDDA23CA18F}Prefabs/NS_OceanRebuild.et";
	// Each copy becomes GetGame().GetWorldEntity(), so the world's own is kept from before the first.
	protected static GenericWorldEntity s_WorldEntity;
	// The latest copy with an ocean; the next rebuild deletes it.
	protected static IEntity s_Copy;

	static BaseContainer GetWorldSettings(BaseWorld world)
	{
		if (!s_WorldEntity || s_WorldEntity.GetWorld() != world)
			s_WorldEntity = GetGame().GetWorldEntity();
		if (!s_WorldEntity || s_WorldEntity.GetWorld() != world || !s_WorldEntity.GetPrefabData())
			return null;
		return s_WorldEntity.GetPrefabData().GetPrefab();
	}

	static bool ValidateInputs(BaseContainer source, out string reason)
	{
		Resource prefab;
		IEntitySource copy;
		return PrepareCopy(source, prefab, copy, reason, true);
	}

	protected static bool PrepareCopy(BaseContainer source, out Resource prefab, out IEntitySource copy, out string reason, bool validateOnly = false)
	{
		reason = "";
		if (!source)
		{
			reason = "world entity has no prefab settings to rebuild its ocean";
			return false;
		}
		prefab = Resource.Load(PREFAB);
		if (prefab && prefab.IsValid())
			copy = prefab.GetResource().ToEntitySource();
		if (!copy || !copy.GetClassName().ToType().IsInherited(GenericWorldEntity))
		{
			reason = "expected a world entity prefab at " + PREFAB;
			return false;
		}
		if (validateOnly)
		{
			// Exercise the same field writes without altering the cached prefab or spawning an ocean.
			prefab = BaseContainerTools.CreateContainer(copy.GetClassName());
			if (!prefab || !prefab.IsValid())
			{
				reason = "cannot create a temporary world entity for ocean validation";
				return false;
			}
			copy = prefab.GetResource().ToEntitySource();
		}
		ResourceName emptyMaterial;
		if (!copy || !copy.Set("OceanMaterial", emptyMaterial) || !copy.Set("OceanSimulation", emptyMaterial))
		{
			reason = "ocean rebuild prefab does not accept ocean materials";
			return false;
		}
		return CopySettings(source, copy, reason);
	}

	static bool Rebuild(BaseWorld world, ResourceName surface, ResourceName simulation, out bool cleared, out string reason, bool clearFirst = true)
	{
		cleared = false;
		Resource prefab;
		IEntitySource copy;
		if (!PrepareCopy(GetWorldSettings(world), prefab, copy, reason))
			return false;
		IEntity builder;
		if (!ReplaceOcean(world, prefab, copy, surface, simulation, builder, cleared, reason, clearFirst))
			return false;
		if (s_Copy)
			delete s_Copy;
		s_Copy = builder;
		return true;
	}

#ifdef WORKBENCH
	//! Editor spawns apply the ocean without becoming authored entities or changing its material assignments.
	static bool RebuildEditor(GenericWorldEntity ocean, ResourceName surface, ResourceName simulation, out string reason)
	{
		WorldEditorAPI api;
		if (ocean) api = ocean._WB_GetEditorAPI();
		IEntitySource source;
		if (api && !api.IsGameMode()) source = api.EntityToSource(ocean);
		Resource prefab;
		IEntitySource copy;
		if (!PrepareCopy(source, prefab, copy, reason))
			return false;
		IEntity builder;
		bool cleared;
		bool complete = ReplaceOcean(ocean.GetWorld(), prefab, copy, surface, simulation, builder, cleared, reason);
		if (!complete && cleared)
		{
			ResourceName oldSurface, oldSimulation;
			string restoreReason;
			if (!source.Get("OceanMaterial", oldSurface) || !source.Get("OceanSimulation", oldSimulation)
				|| !Spawn(ocean.GetWorld(), prefab, copy, oldSurface, oldSimulation, builder, restoreReason))
				reason += "; could not restore the editor ocean: " + restoreReason;
		}
		delete builder;
		return complete;
	}
#endif

	protected static bool ReplaceOcean(BaseWorld world, Resource prefab, IEntitySource copy, ResourceName surface, ResourceName simulation,
		out IEntity builder, out bool cleared, out string reason, bool clearFirst = true)
	{
		if (surface.IsEmpty() || simulation.IsEmpty())
		{
			reason = "ocean rebuild requires a surface and a simulation material";
			return false;
		}
		IEntity destroyer;
		if (clearFirst)
		{
			if (!Spawn(world, prefab, copy, "", "", destroyer, reason))
				return false;
			cleared = true;
		}
		bool complete = Spawn(world, prefab, copy, surface, simulation, builder, reason);
		delete destroyer;
		return complete;
	}

	protected static bool Spawn(BaseWorld world, Resource prefab, IEntitySource copy, ResourceName surface, ResourceName simulation, out IEntity entity, out string reason)
	{
		if (copy.Set("OceanMaterial", surface) && copy.Set("OceanSimulation", simulation))
			entity = GetGame().SpawnEntityPrefab(prefab, world);
		if (entity)
			return true;
		reason = "could not spawn " + PREFAB;
		return false;
	}

	//! Every value the world entity carries and none it lacks. Its components, editor data and BSP tree stay with the world.
	protected static bool CopySettings(BaseContainer from, BaseContainer to, out string reason)
	{
		int count = from.GetNumVars();
		for (int i = 0; i < count; i++)
		{
			DataVarType type = from.GetDataVarType(i);
			if (type == DataVarType.OBJECT || type == DataVarType.OBJECT_ARRAY || type == DataVarType.POINTER)
				continue;
			string name = from.GetVarName(i);
			if (!from.IsVariableSet(name))
				to.ClearVariable(name);
			else if (!CopyVariable(from, to, name, type))
			{
				reason = "cannot copy the world entity's " + name;
				return false;
			}
		}
		return true;
	}

	protected static bool CopyVariable(BaseContainer from, BaseContainer to, string name, DataVarType type)
	{
		if (type == DataVarType.SCALAR)
		{
			float scalar;
			return from.Get(name, scalar) && to.Set(name, scalar);
		}
		if (type == DataVarType.INTEGER || type == DataVarType.FLAGS)
		{
			int integer;
			return from.Get(name, integer) && to.Set(name, integer);
		}
		if (type == DataVarType.BOOLEAN)
		{
			bool flag;
			return from.Get(name, flag) && to.Set(name, flag);
		}
		// Containers read and write four-component vectors as text.
		if (type == DataVarType.STRING || type == DataVarType.VECTOR4)
		{
			string text;
			return from.Get(name, text) && to.Set(name, text);
		}
		if (type == DataVarType.RESOURCE_NAME)
		{
			ResourceName resourceName;
			return from.Get(name, resourceName) && to.Set(name, resourceName);
		}
		if (type == DataVarType.VECTOR3)
		{
			vector vec;
			return from.Get(name, vec) && to.Set(name, vec);
		}
		if (type == DataVarType.RESOURCE_NAME_ARRAY)
		{
			array<ResourceName> resourceNames = {};
			return from.Get(name, resourceNames) && to.Set(name, resourceNames);
		}
		return false;
	}
}
