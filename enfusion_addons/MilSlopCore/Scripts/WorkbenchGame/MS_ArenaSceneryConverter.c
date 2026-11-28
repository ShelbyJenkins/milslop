#ifdef WORKBENCH
// Native destruction only supports world-baked entities. Convert disposable
// snapshot clones so authors can place ordinary scenery, including compositions.
class MS_ArenaSceneryConverter
{
	static const ResourceName PREFAB = "{D08DD200497ADC83}Prefabs/Runtime/MS_RuntimeScenery.et";

	IEntitySource Convert(WorldEditorAPI api, IEntitySource source, map<IEntitySource, string> names, out string reason)
	{
		array<EntityID> children = {};
		for (int i; i < source.GetNumChildren(); i++)
		{
			IEntitySource childSource = source.GetChild(i);
			children.Insert(childSource.GetID());
		}
		api.BeginEditSequence(source);
		bool valid = true;
		foreach (EntityID id : children)
			if (!Convert(api, api.FindEntityByID(id), names, reason)) { valid = false; break; }
		api.EndEditSequence(source);
		if (!valid) return null;
		string type = source.GetClassName();
		if (type != "Tree" && type != "SCR_DestructibleEntity")
		{
			if (EnableDestruction(api, source)) return source;
			reason = "could not enable prop destruction";
			return null;
		}
		bool enabled;
		if (!source.Get("Enabled", enabled) || !enabled) return source;

		// Inherited members cannot be removed from an instance. Keep an inert
		// transform node and put the converted body beneath it. Rebase roots.
		bool inherited = MS_ArenaContentSource.IsNativeChild(source);
		vector position, angles;
		float scale;
		source.Get("coords", position);
		source.Get("angles", angles);
		source.Get("scale", scale);
		IEntitySource original = source;
		if (!inherited) original = api.CreateClonedEntity(source, "", null, false);
		if (!original) { reason = "could not copy native scenery settings"; return null; }
		api.BeginEditSequence(source);
		IEntitySource body = source;
		if (inherited)
		{
			body = api.CreateEntity(PREFAB, "", source.GetLayerID(), source, vector.Zero, vector.Zero);
			position = vector.Zero;
			angles = vector.Zero;
			scale = 1;
			if (body) names.Set(body, "");
			valid = body != null;
		}
		else
		{
			valid = api.ChangeObjectClass(source, null, "GenericEntity");
			if (valid) source.SetAncestor(PREFAB);
		}
		if (inherited && body) api.BeginEditSequence(body);
		MS_ArenaSceneryWriter writer = new MS_ArenaSceneryWriter(api, body);
		if (valid) valid = writer.Put(null, "coords", position.ToString(false))
			&& writer.Put(null, "angles", angles.ToString(false)) && writer.Put(null, "scale", scale.ToString());
		for (int c; valid && c < original.GetComponentCount(); c++)
		{
			IEntityComponentSource componentSource = original.GetComponent(c);
			int component = FindComponent(body, componentSource.GetClassName());
			if (component < 0)
			{
				api.CreateComponent(body, componentSource.GetClassName());
				component = FindComponent(body, componentSource.GetClassName());
			}
			valid = component >= 0 && writer.Copy(componentSource, { new ContainerIdPathEntry("components", component) });
		}
		if (valid) valid = writer.Damage(original, { new ContainerIdPathEntry("components", FindComponent(body, "SCR_DestructionMultiPhaseComponent")) });
		array<ref ContainerIdPathEntry> rpl = { new ContainerIdPathEntry("components", FindComponent(body, "RplComponent")) };
		if (valid) valid = writer.Put(rpl, "Enabled", "1") && writer.Put(rpl, "Rpl State Override", "Runtime");
		if (inherited && body) api.EndEditSequence(body);
		if (valid && inherited)
		{
			valid = api.SetVariableValue(source, null, "Enabled", "0");
			array<string> disable = { "MeshObject", "RigidBody" };
			foreach (string kind : disable)
			{
				int index = FindComponent(source, kind);
				if (valid && index >= 0) valid = api.SetVariableValue(source, { new ContainerIdPathEntry("components", index) }, "Enabled", "0");
			}
		}
		api.EndEditSequence(source);
		if (!inherited) api.DeleteEntity(original);
		if (!valid)
		{
			reason = writer.m_sReason;
			if (reason.IsEmpty()) reason = "could not convert native scenery";
			return null;
		}
		return source;
	}

	// Base-game props inherit their destruction and its replication switched off.
	// A fixed prop gets both. A free-moving prop breaks on contact, so it keeps
	// what it has, as does a prop whose placement sets the switch itself.
	protected static bool EnableDestruction(WorldEditorAPI api, IEntitySource source)
	{
		if (MS_ArenaContentSource.MovesAlone(source)) return true;
		for (int i; i < source.GetComponentCount(); i++)
		{
			IEntityComponentSource destruction = source.GetComponent(i);
			if (!destruction.GetClassName().EndsWith("DestructionMultiPhaseComponent") || destruction.IsVariableSetDirectly("Enabled")) continue;
			// Workbench can rebuild the clone after either write. Enable the dependency first.
			array<int> switches = { FindComponent(source, "RplComponent"), i };
			foreach (int component : switches)
			{
				bool enabled;
				if (component < 0 || (source.GetComponent(component).Get("Enabled", enabled) && enabled)) continue;
				if (!api.SetVariableValue(source, { new ContainerIdPathEntry("components", component) }, "Enabled", "1")) return false;
			}
		}
		return true;
	}

	protected static int FindComponent(IEntitySource source, string type)
	{
		for (int i; i < source.GetComponentCount(); i++)
			if (source.GetComponent(i).GetClassName() == type) return i;
		return -1;
	}
}

// Editor mutations preserve copied values when subsequent edits rebuild a clone.
class MS_ArenaSceneryWriter
{
	string m_sReason;
	protected WorldEditorAPI m_API;
	protected IEntitySource m_Entity;

	void MS_ArenaSceneryWriter(WorldEditorAPI api, IEntitySource entity)
	{
		m_API = api;
		m_Entity = entity;
	}

	protected static array<ref ContainerIdPathEntry> Path(array<ref ContainerIdPathEntry> parent, string key, int index = -1)
	{
		array<ref ContainerIdPathEntry> result = {};
		if (parent) foreach (ContainerIdPathEntry entry : parent) result.Insert(entry);
		result.Insert(new ContainerIdPathEntry(key, index));
		return result;
	}

	protected BaseContainer Resolve(array<ref ContainerIdPathEntry> path)
	{
		BaseContainer result = m_Entity;
		if (path) foreach (ContainerIdPathEntry entry : path)
		{
			if (entry.PropertyName == "components" && result.ToEntitySource()) result = result.ToEntitySource().GetComponent(entry.Index);
			else if (entry.Index < 0) result = result.GetObject(entry.PropertyName);
			else result = result.GetObjectArray(entry.PropertyName).Get(entry.Index);
		}
		return result;
	}

	bool Put(array<ref ContainerIdPathEntry> path, string key, string value)
	{
		if (m_API.SetVariableValue(m_Entity, path, key, value)) return true;
		m_sReason = "could not set runtime scenery property " + key;
		return false;
	}

	bool Damage(BaseContainer source, array<ref ContainerIdPathEntry> path)
	{
		float health;
		bool deleteFinal, total;
		source.Get("MaxHealth", health);
		source.Get("DestroyAtNoHealth", deleteFinal);
		source.Get("m_bTotalDestructionEnabled", total);
		string maximum = "3.402823e+38";
		if (total)
		{
			float threshold;
			source.Get("m_fTotalDestructionThreshold", threshold);
			maximum = threshold.ToString();
		}
		if (!Put(path, "Enabled", "1") || !Put(path, "m_bDeleteAfterFinalPhase", deleteFinal.ToString(true))
			|| !Put(path, "m_fDamageThresholdMaximum", maximum)
			|| !CopyValue(source, "m_fMomentumToDamageScale", path, "m_fMomentumToDamageScale")
			|| !CopyValue(source, "m_eMaterialSoundType", path, "m_eMaterialSoundType")
			|| !CopyValue(source, "m_bRemoveChildrenOnDestroy", path, "m_bDestroyChildrenWhenDestroyed")
			|| !CopyValue(source, "m_aDestroySpawnObjects", path, "m_DestroySpawnObjects")) return false;
		m_sReason = "could not create runtime scenery hit zone";
		BaseContainerList hitZones = Resolve(path).GetObjectArray("Additional hit zones");
		if ((!hitZones || hitZones.Count() == 0) && !m_API.CreateObjectArrayVariableMember(m_Entity, path, "Additional hit zones", "SCR_HitZone", 0)) return false;
		array<ref ContainerIdPathEntry> hit = Path(path, "Additional hit zones", 0);
		if (Resolve(hit).GetName() != "Default") Resolve(hit).SetName("Default");
		if (!Put(hit, "HZDefault", "1")) return false;
		array<string> multipliers = { "Collision multiplier", "Melee multiplier", "Kinetic multiplier", "Fragmentation multiplier", "Explosive multiplier", "Incendiary multiplier", "BaseDamageMultiplier", "DamageReduction", "DamageThreshold" };
		foreach (string key : multipliers)
			if (!CopyValue(source, key, hit, key)) return false;
		array<BaseContainer> phases = { source.GetObject("FirstDestructionPhase") };
		BaseContainerList middle = source.GetObjectArray("DamagePhases");
		for (int p; middle && p < middle.Count(); p++) phases.Insert(middle.Get(p));
		phases.Insert(source.GetObject("LastDestructionPhase"));
		if (!Put(path, "m_aDamagePhases", "")) return false;
		float previous = 1;
		for (int index = 1; index < phases.Count(); index++)
		{
			BaseContainer phase = phases[index];
			float threshold;
			if (!phase || !phase.Get("Threshold", threshold) || threshold < 0 || threshold >= previous)
			{
				m_sReason = "native scenery has invalid damage phase thresholds";
				return false;
			}
			string phaseHealth = (health * (previous - threshold)).ToString();
			if (index == 1) { if (!Put(path, "m_fBaseHealth", phaseHealth)) return false; }
			else if (!Put(Path(path, "m_aDamagePhases", index - 2), "m_fPhaseHealth", phaseHealth)) return false;
			m_sReason = "could not create runtime scenery damage phase";
			if (!m_API.CreateObjectArrayVariableMember(m_Entity, path, "m_aDamagePhases", "SCR_DamagePhaseData", index - 1)) return false;
			array<ref ContainerIdPathEntry> converted = Path(path, "m_aDamagePhases", index - 1);
			if (!Put(converted, "m_fPhaseHealth", "0") || !CopyValue(phase, "m_sPhaseModel", converted, "m_PhaseModel")
				|| !CopyValue(phase, "m_bUseMaterialFromParent", converted, "m_bUseMaterialsFromParent")) return false;
			BaseContainer effects = phases[index - 1];
			if (deleteFinal && index == phases.Count() - 1) effects = phase;
			if (!CopyValue(effects, "m_aPhaseDestroySpawnObjects", converted, "m_PhaseDestroySpawnObjects")) return false;
			previous = threshold;
		}
		if (health > 0 && previous == 0) return true;
		m_sReason = "native scenery must have positive health and a final zero-health phase";
		return false;
	}

	// Copy inherited values too: deltas from a different ancestry lose settings.
	bool Copy(BaseContainer source, array<ref ContainerIdPathEntry> path, bool includeDefaults = false)
	{
		for (int i; i < source.GetNumVars(); i++)
		{
			string key = source.GetVarName(i);
			if (source.GetDataVarType(i) == DataVarType.POINTER) continue;
			BaseContainer ancestor = source;
			while (ancestor && !ancestor.IsVariableSet(key)) ancestor = ancestor.GetAncestor();
			if (!includeDefaults && !ancestor) continue;
			m_sReason = "could not copy native scenery property " + source.GetClassName() + "." + key;
			if (!CopyValue(source, key, path, key)) return false;
		}
		return true;
	}

	bool CopyValue(BaseContainer source, string key, array<ref ContainerIdPathEntry> path, string destination)
	{
		bool b;
		float f;
		int n;
		string s;
		vector v;
		array<bool> booleans = {};
		array<float> scalars = {};
		array<int> integers = {};
		array<string> strings = {};
		array<ResourceName> resources = {};
		array<vector> vectors = {};
		int variable = source.GetVarIndex(key);
		if (variable < 0) { m_sReason = "missing native scenery property " + key; return false; }
		switch (source.GetDataVarType(variable))
		{
			case DataVarType.BOOLEAN: if (source.Get(key, b)) return Put(path, destination, b.ToString(true)); break;
			case DataVarType.SCALAR: if (source.Get(key, f)) return Put(path, destination, f.ToString()); break;
			case DataVarType.INTEGER: if (source.Get(key, n)) return Put(path, destination, n.ToString()); break;
			case DataVarType.STRING:
			case DataVarType.RESOURCE_NAME: if (source.Get(key, s)) return Put(path, destination, s); break;
			case DataVarType.VECTOR3: if (source.Get(key, v)) return Put(path, destination, v.ToString(false)); break;
			case DataVarType.BOOLEAN_ARRAY: if (source.Get(key, booleans) && Put(path, destination, "")) return Resolve(path).Set(destination, booleans); break;
			case DataVarType.SCALAR_ARRAY: if (source.Get(key, scalars) && Put(path, destination, "")) return Resolve(path).Set(destination, scalars); break;
			case DataVarType.INTEGER_ARRAY: if (source.Get(key, integers) && Put(path, destination, "")) return Resolve(path).Set(destination, integers); break;
			case DataVarType.RESOURCE_NAME_ARRAY: if (source.Get(key, resources) && Put(path, destination, "")) return Resolve(path).Set(destination, resources); break;
			case DataVarType.STRING_ARRAY: if (source.Get(key, strings) && Put(path, destination, "")) return Resolve(path).Set(destination, strings); break;
			case DataVarType.VECTOR3_ARRAY: if (source.Get(key, vectors) && Put(path, destination, "")) return Resolve(path).Set(destination, vectors); break;
			case DataVarType.OBJECT:
			{
				BaseContainer object = source.GetObject(key);
				if (!object) return Put(path, destination, "");
				if (!m_API.CreateObjectVariableMember(m_Entity, path, destination, object.GetClassName())) break;
				array<ref ContainerIdPathEntry> nested = Path(path, destination);
				if (!object.GetName().IsEmpty()) Resolve(nested).SetName(object.GetName());
				return Copy(object, nested, true);
			}
			case DataVarType.OBJECT_ARRAY:
			{
				BaseContainerList objects = source.GetObjectArray(key);
				BaseContainerList existing = Resolve(path).GetObjectArray(destination);
				int count;
				if (objects) count = objects.Count();
				for (int remove = existing.Count() - 1; remove >= count; remove--)
					if (!m_API.RemoveObjectArrayVariableMember(m_Entity, path, destination, remove)) return false;
				for (int o; objects && o < objects.Count(); o++)
				{
					BaseContainer member = objects.Get(o);
					existing = Resolve(path).GetObjectArray(destination);
					if (o < existing.Count() && existing.Get(o).GetClassName() != member.GetClassName())
					{
						m_sReason = "incompatible inherited scenery block " + destination;
						return false;
					}
					if (o >= existing.Count() && !m_API.CreateObjectArrayVariableMember(m_Entity, path, destination, member.GetClassName(), o))
					{
						m_sReason = "could not copy scenery object " + member.GetClassName();
						return false;
					}
					array<ref ContainerIdPathEntry> memberPath = Path(path, destination, o);
					if (!member.GetName().IsEmpty()) Resolve(memberPath).SetName(member.GetName());
					if (!Copy(member, memberPath, true)) return false;
				}
				return true;
			}
		}
		m_sReason = "could not copy native scenery property " + source.GetClassName() + "." + key;
		return false;
	}
}
#endif
