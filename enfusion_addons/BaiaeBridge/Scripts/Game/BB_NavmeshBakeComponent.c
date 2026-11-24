[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Server navmesh rebuild after settling, reattachment by a hinge or bolt, and deletion. An optional hidden filler mesh bridges deck seams in the navmesh.")]
class BB_NavmeshBakeComponentClass : ScriptComponentClass
{
}

//! Rebuilds the previous and current bounds using the Game Master navmesh API.
//! A bake captures one pose; normal wave motion does not trigger continuous rebuilds.
//! The filler needs a mesh collider in the Navmesh layer; support boxes omit that bit.
class BB_NavmeshBakeComponent : ScriptComponent
{
	static const float FILLER_MASS = 1;

	[Attribute("10", UIWidgets.EditBox, "Seconds after the body appears before its first bake, for it to settle on the water.", params: "0 inf")]
	protected float m_fSettleSeconds;

	[Attribute("1", UIWidgets.EditBox, "Seconds between checks of whether a hinge or bolt holds the body.", params: "0.1 inf")]
	protected float m_fCheckSeconds;

	[Attribute("", UIWidgets.ResourcePickerThumbnail, "Hidden mesh merged into this body in the Navmesh layer before its first bake. Bridges deck gaps without physical contacts. Empty adds none.", "xob", category: "Filler")]
	protected ResourceName m_sFillerMesh;

	[Attribute("0 0 0", UIWidgets.EditBox, "Where the filler mesh's origin sits in the body's model space, in metres.", category: "Filler")]
	protected vector m_vFillerOffset;

	//! The areas baked last, which the next bake also covers so the deck is baked out where it was.
	protected ref array<ref Tuple2<vector, vector>> m_aBakedAreas;
	protected ref array<bool> m_aBakedRoads;
	protected bool m_bHeld;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || Replication.IsClient())
			return;

		GetGame().GetCallqueue().CallLater(FirstBake, m_fSettleSeconds * 1000, false);
	}

	protected void FirstBake()
	{
		IEntity owner = GetOwner();
		if (!owner || !SCR_AIWorld.Cast(GetGame().GetAIWorld()))
			return;

		AddFiller(owner);
		Bake(owner);
		m_bHeld = IsHeld(owner);
		GetGame().GetCallqueue().CallLater(CheckHeld, m_fCheckSeconds * 1000, true);
	}

	protected void AddFiller(IEntity owner)
	{
		if (m_sFillerMesh.IsEmpty())
			return;

		Physics body = owner.GetPhysics();
		Resource mesh = Resource.Load(m_sFillerMesh);
		if (!body || !body.IsDynamic() || !mesh || !mesh.IsValid())
		{
			Print("BB_NavmeshBakeComponent: " + owner.GetName() + " has no dynamic body or no valid filler mesh, so the navmesh may not cross its gaps", LogLevel.WARNING);
			return;
		}

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		owner.GetWorldTransform(params.Transform);
		params.Transform[3] = m_vFillerOffset.Multiply4(params.Transform);
		IEntity filler = GetGame().SpawnEntity(GenericEntity, owner.GetWorld(), params);
		if (!filler)
			return;

		filler.SetObject(mesh.GetResource().ToVObject(), "");
		filler.ClearFlags(EntityFlags.VISIBLE);
		if (!Physics.CreateDynamic(filler, FILLER_MASS, EPhysicsLayerDefs.Navmesh))
		{
			Print("BB_NavmeshBakeComponent: the filler mesh of " + owner.GetName() + " has no colliders", LogLevel.WARNING);
			delete filler;
			return;
		}

		owner.AddChild(filler, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM | EAddChildFlags.MERGE_PHYSICS);
	}

	//! Server: bakes again now if the first bake has run; the first bake takes in whatever exists by then.
	void Rebake()
	{
		if (m_aBakedAreas)
			Bake(GetOwner());
	}

	protected void CheckHeld()
	{
		IEntity owner = GetOwner();
		if (!owner)
			return;

		bool held = IsHeld(owner);
		if (held && !m_bHeld)
		{
			Print("BB_NavmeshBakeComponent: a hinge or bolt holds " + owner.GetName() + " again, so the navmesh around it is baked again", LogLevel.NORMAL);
			Bake(owner);
		}
		m_bHeld = held;
	}

	protected bool IsHeld(IEntity owner)
	{
		PM_MooringComponent mooring = PM_MooringComponent.Cast(owner.FindComponent(PM_MooringComponent));
		IEntity child = owner.GetChildren();
		while (child)
		{
			BB_DockClevisComponent joint = BB_DockClevisComponent.Cast(child.FindComponent(BB_DockClevisComponent));
			BB_DockClevisHalfComponent half = BB_DockClevisHalfComponent.Cast(child.FindComponent(BB_DockClevisHalfComponent));
			if (half)
				joint = half.GetJoint();
			if (joint && joint.IsBound() && !joint.IsDestroyed())
				return true;

			if (child.FindComponent(BB_BridgeBoltComponent))
			{
				PM_FittingComponent bolt = PM_FittingComponent.Cast(child.FindComponent(PM_FittingComponent));
				if (bolt && !bolt.IsDestroyed() && mooring && mooring.IsPointAttached(child))
					return true;
			}

			child = child.GetSibling();
		}
		return false;
	}

	protected void Bake(IEntity owner, bool deleting = false)
	{
		SCR_AIWorld aiWorld = SCR_AIWorld.Cast(GetGame().GetAIWorld());
		if (!aiWorld || !owner)
			return;

		array<ref Tuple2<vector, vector>> areas = {};
		array<bool> roads = {};
		aiWorld.GetNavmeshRebuildAreas(owner, areas, roads);
		BB_BridgeRampComponent ramp = BB_BridgeRampComponent.Cast(owner.FindComponent(BB_BridgeRampComponent));
		if (ramp)
		{
			array<IEntity> plates = {};
			ramp.GetStaticPlates(plates);
			foreach (IEntity plate : plates)
			{
				array<ref Tuple2<vector, vector>> plateAreas = {};
				array<bool> plateRoads = {};
				aiWorld.GetNavmeshRebuildAreas(plate, plateAreas, plateRoads);
				AppendAreas(plateAreas, plateRoads, areas, roads);
			}
		}
		array<ref Tuple2<vector, vector>> request = {};
		array<bool> requestRoads = {};
		AppendAreas(m_aBakedAreas, m_aBakedRoads, request, requestRoads);
		AppendAreas(areas, roads, request, requestRoads);
		if (request.IsEmpty())
			return;

		if (deleting)
		{
			// Delay until the deleted body's colliders no longer participate in the bake.
			GetGame().GetCallqueue().CallLater(aiWorld.RequestNavmeshRebuildAreas, 1000, false, request, requestRoads);
		}
		else
		{
			aiWorld.RequestNavmeshRebuildAreas(request, requestRoads);
			m_aBakedAreas = areas;
			m_aBakedRoads = roads;
		}
	}

	protected void AppendAreas(array<ref Tuple2<vector, vector>> areas, array<bool> roads, notnull array<ref Tuple2<vector, vector>> outAreas, notnull array<bool> outRoads)
	{
		if (!areas)
			return;

		foreach (int index, Tuple2<vector, vector> area : areas)
		{
			outAreas.Insert(new Tuple2<vector, vector>(area.param1, area.param2));
			outRoads.Insert(roads[index]);
		}
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(FirstBake);
		GetGame().GetCallqueue().Remove(CheckHeld);
		if (m_aBakedAreas)
			Bake(owner, true);

		super.OnDelete(owner);
	}
}
