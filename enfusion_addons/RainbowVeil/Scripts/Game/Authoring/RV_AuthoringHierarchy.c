// Typed, hierarchy-aware RainbowVeil authoring compilation.
//
// Runtime identity comes from the configuration on the zone shape object.
// Entity and layer names remain editor labels. Spatially overlapping sibling
// zones are deliberately accepted; only entity-hierarchy nesting is invalid.

enum RV_EAuthoringContractNodeKind
{
	GROUP,
	ZONE,
	LINE_VEIL,
	MOVEMENT_PATH
}

class RV_AuthoringContractNode
{
	RV_EAuthoringContractNodeKind m_eKind;
	int m_iParentIndex = -1;
	bool m_bEnabled = true;
	bool m_bGeometryValid = true;
	bool m_bOwnerTypeValid = true;
	bool m_bOwnerSingletonValid = true;
	bool m_bNestedZoneEntity;
	bool m_bHasNestedZoneDescendant;
	bool m_bHasUncompiledZoneAncestor;
	string m_sZoneId;
	string m_sEditorLabel;

	IEntity m_Entity;
	RV_ZoneConfigurationComponent m_Configuration;
}

class RV_CompiledAuthoringContract
{
	ref array<string> m_aZoneIds = {};
	ref array<int> m_aZoneNodeIndices = {};
	// Veil modifiers of every kind, each with the zone node that owns it.
	ref array<int> m_aModifierNodeIndices = {};
	ref array<int> m_aModifierOwnerZoneNodeIndices = {};

	int FindModifierOwnerZoneNodeIndex(int modifierNodeIndex)
	{
		int index = m_aModifierNodeIndices.Find(modifierNodeIndex);
		if (index == -1)
			return -1;
		return m_aModifierOwnerZoneNodeIndices[index];
	}
}

class RV_AuthoringContractCompiler
{
	static bool IsCanonicalZoneId(string zoneId)
	{
		if (zoneId.IsEmpty())
			return false;

		const string firstCharacters = "abcdefghijklmnopqrstuvwxyz0123456789";
		const string remainingCharacters = "abcdefghijklmnopqrstuvwxyz0123456789-_";
		if (firstCharacters.IndexOf(zoneId.Substring(0, 1)) == -1)
			return false;

		for (int index = 1; index < zoneId.Length(); index++)
		{
			if (remainingCharacters.IndexOf(zoneId.Substring(index, 1)) == -1)
				return false;
		}
		return true;
	}

	static bool Compile(notnull array<ref RV_AuthoringContractNode> nodes, out RV_CompiledAuthoringContract compiled,
		out string failureReason)
	{
		compiled = null;
		failureReason = "";
		if (!ValidateParentGraph(nodes, failureReason))
			return false;

		RV_CompiledAuthoringContract result = new RV_CompiledAuthoringContract();
		for (int nodeIndex = 0; nodeIndex < nodes.Count(); nodeIndex++)
		{
			RV_AuthoringContractNode node = nodes[nodeIndex];
			if (!node || node.m_eKind != RV_EAuthoringContractNodeKind.ZONE)
				continue;
			if (node.m_bNestedZoneEntity || node.m_bHasNestedZoneDescendant
				|| FindNearestAncestorOfKind(nodes, node.m_iParentIndex, RV_EAuthoringContractNodeKind.ZONE) != -1)
			{
				failureReason = string.Format("nested_zone_root:%1", node.m_sZoneId);
				return false;
			}
			if (!node.m_bEnabled)
				continue;

			if (!node.m_bOwnerTypeValid)
			{
				failureReason = "zone_configuration_owner_wrong_type";
				return false;
			}
			if (!node.m_bOwnerSingletonValid)
			{
				failureReason = "duplicate_zone_configuration_owner";
				return false;
			}
			if (node.m_sZoneId.IsEmpty())
			{
				failureReason = "enabled_zone_id_empty";
				return false;
			}
			if (!IsCanonicalZoneId(node.m_sZoneId))
			{
				failureReason = string.Format("invalid_zone_id:%1", node.m_sZoneId);
				return false;
			}
			if (result.m_aZoneIds.Contains(node.m_sZoneId))
			{
				failureReason = string.Format("duplicate_zone_id:%1", node.m_sZoneId);
				return false;
			}
			if (!node.m_bGeometryValid)
			{
				failureReason = string.Format("invalid_zone_geometry:%1", node.m_sZoneId);
				return false;
			}

			result.m_aZoneIds.Insert(node.m_sZoneId);
			result.m_aZoneNodeIndices.Insert(nodeIndex);
		}

		// Each compiled zone owns at most one shape modifier and one motion modifier.
		for (int modifierNodeIndex = 0; modifierNodeIndex < nodes.Count(); modifierNodeIndex++)
		{
			RV_AuthoringContractNode modifier = nodes[modifierNodeIndex];
			if (!modifier || !IsVeilModifierKind(modifier.m_eKind) || !modifier.m_bEnabled)
				continue;

			int inheritedZoneNodeIndex =
				FindNearestAncestorOfKind(nodes, modifier.m_iParentIndex, RV_EAuthoringContractNodeKind.ZONE);
			if (inheritedZoneNodeIndex != -1 && !nodes[inheritedZoneNodeIndex].m_bEnabled)
				continue;
			if (!modifier.m_bOwnerTypeValid)
			{
				failureReason = "veil_modifier_owner_wrong_type";
				return false;
			}
			if (!modifier.m_bOwnerSingletonValid)
			{
				failureReason = "duplicate_veil_modifier_link_owner";
				return false;
			}
			if (modifier.m_bHasUncompiledZoneAncestor && inheritedZoneNodeIndex == -1)
			{
				failureReason = "veil_modifier_parent_zone_not_enabled";
				return false;
			}
			if (inheritedZoneNodeIndex == -1)
			{
				failureReason = string.Format("orphan_veil_modifier:%1", modifier.m_sEditorLabel);
				return false;
			}
			if (result.m_aZoneNodeIndices.Find(inheritedZoneNodeIndex) == -1)
			{
				failureReason = "veil_modifier_parent_zone_not_enabled";
				return false;
			}

			string ownerZoneId = nodes[inheritedZoneNodeIndex].m_sZoneId;
			bool isMotion = IsVeilMotionKind(modifier.m_eKind);
			for (int existingIndex = 0; existingIndex < result.m_aModifierNodeIndices.Count(); existingIndex++)
			{
				if (result.m_aModifierOwnerZoneNodeIndices[existingIndex] != inheritedZoneNodeIndex)
					continue;
				RV_AuthoringContractNode existing = nodes[result.m_aModifierNodeIndices[existingIndex]];
				if (IsVeilMotionKind(existing.m_eKind) != isMotion)
					continue;
				string modifierKind = "shape";
				if (isMotion)
					modifierKind = "motion";
				failureReason = string.Format("duplicate_%1_modifier:%2", modifierKind, ownerZoneId);
				return false;
			}
			if (!modifier.m_bGeometryValid)
			{
				failureReason = string.Format("invalid_veil_modifier_geometry:%1", ownerZoneId);
				return false;
			}

			result.m_aModifierNodeIndices.Insert(modifierNodeIndex);
			result.m_aModifierOwnerZoneNodeIndices.Insert(inheritedZoneNodeIndex);
		}

		compiled = result;
		return true;
	}

	static bool IsVeilModifierKind(RV_EAuthoringContractNodeKind kind)
	{
		return kind == RV_EAuthoringContractNodeKind.LINE_VEIL || IsVeilMotionKind(kind);
	}

	static bool IsVeilMotionKind(RV_EAuthoringContractNodeKind kind)
	{
		return kind == RV_EAuthoringContractNodeKind.MOVEMENT_PATH;
	}

	protected static bool ValidateParentGraph(notnull array<ref RV_AuthoringContractNode> nodes, out string failureReason)
	{
		failureReason = "";
		for (int nodeIndex = 0; nodeIndex < nodes.Count(); nodeIndex++)
		{
			RV_AuthoringContractNode node = nodes[nodeIndex];
			if (!node)
			{
				failureReason = "authoring_contract_node_null";
				return false;
			}
			if (node.m_iParentIndex < -1 || node.m_iParentIndex >= nodes.Count() || node.m_iParentIndex == nodeIndex)
			{
				failureReason = "authoring_contract_parent_invalid";
				return false;
			}
		}

		for (int nodeIndex = 0; nodeIndex < nodes.Count(); nodeIndex++)
		{
			RV_AuthoringContractNode node = nodes[nodeIndex];
			int ancestorIndex = node.m_iParentIndex;
			int visitedCount;
			while (ancestorIndex != -1)
			{
				visitedCount++;
				if (visitedCount > nodes.Count())
				{
					failureReason = "authoring_contract_parent_cycle";
					return false;
				}
				ancestorIndex = nodes[ancestorIndex].m_iParentIndex;
			}
		}
		return true;
	}

	protected static int FindNearestAncestorOfKind(notnull array<ref RV_AuthoringContractNode> nodes, int ancestorIndex,
		RV_EAuthoringContractNodeKind kind)
	{
		while (ancestorIndex != -1)
		{
			RV_AuthoringContractNode ancestor = nodes[ancestorIndex];
			if (ancestor.m_eKind == kind)
				return ancestorIndex;
			ancestorIndex = ancestor.m_iParentIndex;
		}
		return -1;
	}
}

class RV_CompiledZoneAuthoring
{
	IEntity m_ZoneEntity;
	RV_ZoneConfigurationComponent m_Configuration;
	// The veil this zone publishes: polygon or line cut, static or moving.
	// Null only for circle zones, which take no modifiers.
	ref RV_CompiledVeilDescriptor m_Veil;

	void RV_CompiledZoneAuthoring(IEntity zoneEntity = null, RV_ZoneConfigurationComponent configuration = null)
	{
		m_ZoneEntity = zoneEntity;
		m_Configuration = configuration;
	}

	string GetZoneId()
	{
		if (!m_Configuration)
			return "";
		return m_Configuration.GetZoneId();
	}
}

class RV_ZoneAuthoringCompiler
{
	// Callers supply the zone owners they actually use. An empty request is
	// empty authoring, never an instruction to scan and validate the world.
	static bool CompileZones(BaseWorld world, notnull array<IEntity> requestedOwners,
		notnull array<ref RV_CompiledZoneAuthoring> outZones, out string failureReason)
	{
		outZones.Clear();
		failureReason = "";
		if (!world)
		{
			failureReason = "world_unavailable";
			return false;
		}

		array<IEntity> owners = {};
		foreach (IEntity requestedOwner : requestedOwners)
		{
			if (!requestedOwner || requestedOwner.IsDeleted() || requestedOwner.GetWorld() != world)
			{
				failureReason = "requested_zone_owner_unavailable";
				return false;
			}
			if (!owners.Contains(requestedOwner))
				owners.Insert(requestedOwner);
		}
		// Selection is replicated by stable ID. Check identity ambiguity even
		// when an explicit owner was supplied, so authority and replicas agree.
		// This reads IDs only; other zones' contents remain unvalidated.
		array<IEntity> discoveredOwners = {};
		CollectZoneOwners(world, discoveredOwners);
		foreach (IEntity owner : owners)
		{
			string requestedId = GetOwnerZoneId(owner);
			if (requestedId.IsEmpty())
				continue;
			foreach (IEntity otherOwner : discoveredOwners)
			{
				if (otherOwner != owner && GetOwnerZoneId(otherOwner) == requestedId)
				{
					failureReason = string.Format("duplicate_zone_id:%1", requestedId);
					return false;
				}
			}
		}
		string settingsFailure;
		foreach (IEntity zoneOwner : owners)
		{
			if (!RV_ZoneSettingsEntity.ValidateChildren(zoneOwner, settingsFailure))
			{
				failureReason = string.Format("invalid_zone_settings:%1:%2", GetOwnerZoneId(zoneOwner), settingsFailure);
				return false;
			}
		}
		if (!RV_PathBayEntity.ValidatePlacement(world, owners, failureReason))
			return false;
		array<ref RV_AuthoringContractNode> nodes = {};
		if (!BuildWorldContractNodes(world, owners, nodes, failureReason))
			return false;
		RV_CompiledAuthoringContract contract;
		if (!RV_AuthoringContractCompiler.Compile(nodes, contract, failureReason))
			return false;

		foreach (int zoneNodeIndex : contract.m_aZoneNodeIndices)
		{
			RV_AuthoringContractNode zoneNode = nodes[zoneNodeIndex];
			outZones.Insert(new RV_CompiledZoneAuthoring(zoneNode.m_Entity, zoneNode.m_Configuration));
		}
		if (outZones.Count() != owners.Count())
		{
			failureReason = "requested_zone_owner_missing";
			outZones.Clear();
			return false;
		}

		// Ownership is settled; now compile each zone's veil from its polygon
		// and its modifiers. Geometry problems name the zone and the reason.
		foreach (RV_CompiledZoneAuthoring veilZone : outZones)
		{
			IEntity lineEntity = null;
			IEntity motionEntity = null;
			foreach (int modifierIndex, int modifierNodeIndex : contract.m_aModifierNodeIndices)
			{
				if (nodes[contract.m_aModifierOwnerZoneNodeIndices[modifierIndex]].m_Entity != veilZone.m_ZoneEntity)
					continue;
				RV_AuthoringContractNode modifierNode = nodes[modifierNodeIndex];
				if (modifierNode.m_eKind == RV_EAuthoringContractNodeKind.LINE_VEIL)
					lineEntity = modifierNode.m_Entity;
				else
					motionEntity = modifierNode.m_Entity;
			}
			string veilFailure;
			RV_CompiledVeilDescriptor descriptor;
			if (!BuildVeilDescriptor(veilZone.m_ZoneEntity, lineEntity, motionEntity, descriptor, veilFailure))
			{
				failureReason = string.Format("invalid_veil_modifier_geometry:%1:%2", veilZone.GetZoneId(), veilFailure);
				outZones.Clear();
				return false;
			}
			veilZone.m_Veil = descriptor;
		}

		return true;
	}

	// Discovery reads identity only. Geometry and settings are validated only
	// when CompileZones receives an explicit request.
	static int CollectZoneOwners(BaseWorld world, notnull array<IEntity> owners)
	{
		owners.Clear();
		array<RV_ZoneConfigurationComponent> configurations = {};
		RV_ZoneConfigurationComponent.CollectRegisteredConfigurations(world, configurations);
		foreach (RV_ZoneConfigurationComponent configuration : configurations)
		{
			IEntity owner = configuration.GetZoneOwner();
			if (!owner || configuration.GetZoneId().IsEmpty())
				continue;
			if (!owners.Contains(owner))
				owners.Insert(owner);
		}
		return owners.Count();
	}

	static string GetOwnerZoneId(IEntity owner)
	{
		if (!owner || owner.IsDeleted())
			return "";
		RV_ZoneConfigurationComponent configuration =
			RV_ZoneConfigurationComponent.Cast(owner.FindComponent(RV_ZoneConfigurationComponent));
		if (configuration)
			return configuration.GetZoneId();
		return "";
	}

	// Compiles one zone's veil. A polygon zone without modifiers yields a
	// static polygon descriptor; a circle zone yields none and accepts no
	// modifiers. Every check here names its reason for the compile failure.
	static bool BuildVeilDescriptor(IEntity zoneEntity, IEntity lineEntity, IEntity motionEntity,
		out RV_CompiledVeilDescriptor descriptor, out string failureReason)
	{
		descriptor = null;
		failureReason = "";
		RV_ZonePolylineEntity polygonEntity = RV_ZonePolylineEntity.Cast(zoneEntity);
		if (!polygonEntity)
		{
			if (lineEntity || motionEntity)
			{
				failureReason = "owner_not_polygon";
				return false;
			}
			return true;
		}

		RV_CompiledVeilDescriptor compiled = new RV_CompiledVeilDescriptor();
		if (!polygonEntity.BuildGeometryDescriptor(compiled, failureReason))
			return false;
		array<vector> controlPoints = compiled.m_aBoundControlPoints;

		if (lineEntity)
		{
			RV_LineVeilEntity line = RV_LineVeilEntity.Cast(lineEntity);
			if (!line || !line.ApplyToDescriptor(compiled))
			{
				failureReason = "line_needs_two_distinct_open_points";
				return false;
			}
		}

		if (motionEntity)
		{
			compiled.m_MotionEntity = motionEntity;
			RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(motionEntity);
			if (!path)
			{
				failureReason = "motion_owner_wrong_type";
				return false;
			}
			if (polygonEntity.IsPath())
			{
				// The wall reaches just past the zone's outer wall on both sides.
				RV_ZoneConfigurationComponent configuration = RV_ZoneConfigurationComponent.Cast(
					zoneEntity.FindComponent(RV_ZoneConfigurationComponent));
				float reach = 1;
				if (configuration)
					reach += configuration.GetOuterBounds();
				RV_CompiledVeilDescriptor wall;
				if (!path.CompileZoneWall(controlPoints, reach, wall, failureReason))
					return false;
				compiled.m_MovingWall = wall;
			}
			else if (!compiled.IsStraightWall())
			{
				failureReason = "movement_path_requires_straight_wall_or_path_zone";
				return false;
			}
			else if (!path.CompileMovement(compiled, failureReason))
				return false;
		}

		compiled.ResolveWorldWallLength();
		// The authored veil must compose.
		array<vector> staticVertices = {};
		if (!RV_VeilShapeEvaluator.BuildStaticVeilVertices(compiled, staticVertices, failureReason))
			return false;
		RV_ZonePolygon bound;
		if (!compiled.IsStraightWall() && !RV_VeilShapeEvaluator.BuildBoundPolygon(compiled, bound, failureReason))
			return false;
		if (!compiled.m_Motion.IsValid(failureReason))
			return false;

		descriptor = compiled;
		return true;
	}

	static bool TryBuildZoneShape(IEntity entity, out RV_ZoneShape shape)
	{
		string failure;
		return TryBuildZoneShape(entity, shape, failure);
	}

	static bool TryBuildZoneShape(IEntity entity, out RV_ZoneShape shape, out string failure)
	{
		shape = null;
		failure = "";
		RV_ZonePolylineEntity polygonEntity = RV_ZonePolylineEntity.Cast(entity);
		if (polygonEntity)
		{
			RV_CompiledVeilDescriptor descriptor = new RV_CompiledVeilDescriptor();
			if (!polygonEntity.BuildGeometryDescriptor(descriptor, failure))
				return false;
			return RV_VeilShapeEvaluator.BuildStaticVeil(descriptor, shape, failure);
		}

		RV_ZoneCircleEntity circleEntity = RV_ZoneCircleEntity.Cast(entity);
		failure = "zone_shape_missing_or_invalid_circle";
		if (!circleEntity)
			return false;
		RV_ZoneCircle circle;
		if (!circleEntity.BuildShape(circle) || !circle || !circle.IsValid())
			return false;
		shape = circle;
		failure = "";
		return true;
	}

	static IEntity FindNearestZoneAncestor(IEntity candidate)
	{
		while (candidate)
		{
			if (RV_ZonePolylineEntity.Cast(candidate) || RV_ZoneCircleEntity.Cast(candidate))
				return candidate;
			candidate = candidate.GetParent();
		}
		return null;
	}

	protected static bool BuildWorldContractNodes(BaseWorld world, notnull array<IEntity> requestedOwners,
		notnull array<ref RV_AuthoringContractNode> nodes, out string failureReason)
	{
		failureReason = "";
		nodes.Clear();
		array<RV_ZoneConfigurationComponent> configurations = {};
		RV_ZoneConfigurationComponent.CollectRegisteredConfigurations(world, configurations);

		foreach (RV_ZoneConfigurationComponent configuration : configurations)
		{
			if (!configuration || !requestedOwners.Contains(configuration.GetZoneOwner()))
				continue;
			RV_AuthoringContractNode node = new RV_AuthoringContractNode();
			node.m_eKind = RV_EAuthoringContractNodeKind.ZONE;
			node.m_sZoneId = configuration.GetZoneId();
			node.m_Configuration = configuration;
			node.m_Entity = configuration.GetZoneOwner();
			node.m_bOwnerTypeValid = node.m_Entity
				&& (RV_ZonePolylineEntity.Cast(node.m_Entity) || RV_ZoneCircleEntity.Cast(node.m_Entity));
			if (node.m_Entity)
			{
				node.m_bNestedZoneEntity = FindNearestZoneAncestor(node.m_Entity.GetParent()) != null;
				node.m_bHasNestedZoneDescendant = HasNestedZoneDescendant(node.m_Entity);
			}
			if (node.m_bOwnerTypeValid)
			{
				RV_ZoneShape ignoredShape;
				node.m_bGeometryValid = TryBuildZoneShape(node.m_Entity, ignoredShape);
			}
			nodes.Insert(node);
		}

		array<RV_VeilModifierLinkComponent> modifierLinks = {};
		RV_VeilModifierLinkComponent.CollectRegisteredLinks(world, modifierLinks);
		foreach (RV_VeilModifierLinkComponent modifierLink : modifierLinks)
		{
			if (!modifierLink)
				continue;
			RV_AuthoringContractNode modifier = new RV_AuthoringContractNode();
			modifier.m_bEnabled = modifierLink.IsEnabled();
			modifier.m_Entity = modifierLink.GetModifierOwner();
			modifier.m_eKind = RV_EAuthoringContractNodeKind.LINE_VEIL;
			modifier.m_bOwnerTypeValid = false;
			RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(modifier.m_Entity);
			if (RV_LineVeilEntity.Cast(modifier.m_Entity))
			{
				modifier.m_bOwnerTypeValid = true;
			}
			else if (path)
			{
				modifier.m_eKind = RV_EAuthoringContractNodeKind.MOVEMENT_PATH;
				modifier.m_bOwnerTypeValid = true;
			}
			IEntity modifierAncestor;
			if (modifier.m_Entity)
			{
				modifier.m_sEditorLabel = modifier.m_Entity.GetName();
				modifierAncestor = FindNearestZoneAncestor(modifier.m_Entity.GetParent());
			}
			if (path && modifier.m_bEnabled && !path.GetPathZoneId().IsEmpty())
			{
				modifierAncestor = null;
				foreach (RV_ZoneConfigurationComponent target : configurations)
				{
					if (target.GetZoneId() != path.GetPathZoneId()) continue;
					RV_ZonePolylineEntity zone = RV_ZonePolylineEntity.Cast(target.GetZoneOwner());
					if (zone && zone.IsPath()) modifierAncestor = zone;
					break;
				}
				if (!modifierAncestor)
				{
					failureReason = "moving_wall_path_zone_not_found:" + path.GetPathZoneId();
					return false;
				}
			}
			modifier.m_iParentIndex = FindNodeIndexForEntity(nodes, modifierAncestor);
			if (modifier.m_iParentIndex == -1 && modifierAncestor)
				continue;
			nodes.Insert(modifier);
		}

		MarkDuplicateZoneConfigurationOwners(nodes, configurations);
		MarkDuplicateComponentOwners(nodes);
		return true;
	}

	protected static void MarkDuplicateZoneConfigurationOwners(notnull array<ref RV_AuthoringContractNode> nodes,
		notnull array<RV_ZoneConfigurationComponent> configurations)
	{
		foreach (RV_AuthoringContractNode node : nodes)
		{
			if (!node || node.m_eKind != RV_EAuthoringContractNodeKind.ZONE || !node.m_Entity)
				continue;
			int ownerConfigurationCount;
			foreach (RV_ZoneConfigurationComponent configuration : configurations)
			{
				if (configuration && configuration.GetZoneOwner() == node.m_Entity)
					ownerConfigurationCount++;
			}
			if (ownerConfigurationCount > 1)
				node.m_bOwnerSingletonValid = false;
		}
	}

	protected static void MarkDuplicateComponentOwners(notnull array<ref RV_AuthoringContractNode> nodes)
	{
		for (int firstIndex = 0; firstIndex < nodes.Count(); firstIndex++)
		{
			RV_AuthoringContractNode first = nodes[firstIndex];
			if (!first || !RV_AuthoringContractCompiler.IsVeilModifierKind(first.m_eKind) || !first.m_Entity)
				continue;
			for (int secondIndex = firstIndex + 1; secondIndex < nodes.Count(); secondIndex++)
			{
				RV_AuthoringContractNode second = nodes[secondIndex];
				if (!second || second.m_eKind != first.m_eKind || second.m_Entity != first.m_Entity)
					continue;
				first.m_bOwnerSingletonValid = false;
				second.m_bOwnerSingletonValid = false;
			}
		}
	}

	protected static int FindNodeIndexForEntity(notnull array<ref RV_AuthoringContractNode> nodes, IEntity entity)
	{
		if (!entity)
			return -1;
		for (int index = 0; index < nodes.Count(); index++)
		{
			if (nodes[index] && nodes[index].m_Entity == entity)
				return index;
		}
		return -1;
	}

	protected static bool HasNestedZoneDescendant(IEntity entity)
	{
		if (!entity)
			return false;
		IEntity child = entity.GetChildren();
		while (child)
		{
			if (RV_ZonePolylineEntity.Cast(child) || RV_ZoneCircleEntity.Cast(child) || HasNestedZoneDescendant(child))
				return true;
			child = child.GetSibling();
		}
		return false;
	}
}
