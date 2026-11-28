// Disposable live-engine experiment. No production project depends on this addon.
class ALT_ObservedEntity
{
	IEntity Entity;
	string Label;
}

// A lifetime record survives both physical detachment and editor/group reparenting.
// This experiment captures known spawn results, inventory, and descendants. It
// deliberately does not claim to discover arbitrary engine-created debris.
class ALT_OwnershipScope
{
	ref array<ref ALT_ObservedEntity> Entries = {};
	bool Closing;

	void Track(IEntity entity, string label)
	{
		if (!entity)
			return;
		if (Closing)
		{
			SCR_EntityHelper.DeleteEntityAndChildren(entity);
			PrintFormat("[ALT-LATE] rejected=%1", label);
			return;
		}
		foreach (ALT_ObservedEntity existing : Entries)
		{
			if (existing.Entity == entity)
				return;
		}
		ALT_ObservedEntity record = new ALT_ObservedEntity();
		record.Entity = entity;
		record.Label = label;
		Entries.Insert(record);
	}

	void CaptureContents(IEntity entity, string label)
	{
		if (!entity)
			return;
		Track(entity, label);
		IEntity child = entity.GetChildren();
		while (child)
		{
			CaptureContents(child, label + "/child");
			child = child.GetSibling();
		}
		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(entity.FindComponent(InventoryStorageManagerComponent));
		if (inventory)
		{
			array<IEntity> items = {};
			inventory.GetItems(items);
			foreach (IEntity item : items)
				Track(item, label + "/inventory");
		}
	}

	int CountSurvivors(bool logEntities = false)
	{
		int count;
		foreach (ALT_ObservedEntity record : Entries)
		{
			if (!record.Entity || record.Entity.IsDeleted())
				continue;
			count++;
			if (logEntities)
				PrintFormat("[ALT-SURVIVOR] label=%1 prefab=%2 parent=%3", record.Label, record.Entity.GetPrefabData().GetPrefabName(), record.Entity.GetParent());
		}
		return count;
	}

	void Dispose()
	{
		Closing = true;
		// Children/items first. Deletion may null other records; check each again.
		for (int i = Entries.Count() - 1; i >= 0; i--)
		{
			IEntity entity = Entries[i].Entity;
			if (entity && !entity.IsDeleted())
				SCR_EntityHelper.DeleteEntityAndChildren(entity);
		}
	}
}

[ComponentEditorProps(category: "GameScripted/Arena Lifecycle Test", description: "Live virtual hierarchy and durable ownership experiment; requires -altLifecycleTest.")]
class ALT_LifecycleProbeComponentClass : ScriptComponentClass {}

class ALT_LifecycleProbeComponent : ScriptComponent
{
	static ALT_LifecycleProbeComponent Active;
	static const ResourceName LAYER = "{AB4720C156D39E80}Prefabs/ALT_LogicalLayer.et";
	static const ResourceName CHARACTER = "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et";
	static const ResourceName WALL = "{F56A0D9374BC821E}Prefabs/ALT_Wall.et";
	static const ResourceName BARREL = "{C807A312D4F69E5B}Prefabs/ALT_Barrel.et";
	static const ResourceName VEHICLE = "{5674FAEB9AB7BDD0}Prefabs/Vehicles/Wheeled/M998/M998_uncovered.et";
	static const ResourceName GROUP = "{EB1934A70D526CF8}Prefabs/ALT_Group.et";
	static const ResourceName PICKUP = "{3E413771E1834D2F}Prefabs/Weapons/Rifles/M16/Rifle_M16A2.et";

	[RplProp()]
	protected int m_Cycle;
	[RplProp()]
	protected int m_Phase;
	[RplProp()]
	protected ref array<RplId> m_ObservedIds = {};
	[RplProp()]
	protected ref array<string> m_ObservedLabels = {};

	protected ref ALT_OwnershipScope m_Scope;
	protected IEntity m_Root;
	protected IEntity m_Nested;
	protected IEntity m_PhysicalRoot;
	protected SCR_AIGroup m_Group;
	protected ChimeraCharacter m_Walker;
	protected ChimeraCharacter m_Leaver;
	protected ChimeraCharacter m_Casualty;
	protected ChimeraCharacter m_PhysicalControl;
	protected IEntity m_Vehicle;
	protected IEntity m_Barrel;
	protected IEntity m_DroppedWeapon;
	protected IEntity m_Unrelated;
	protected vector m_WalkerStart;
	protected vector m_ControlStart;
	protected float m_Age;
	protected float m_PhaseAge;
	protected float m_LogAge;
	protected bool m_Enabled;
	protected int m_Failures;
	protected int m_SeatStage;
	protected int m_ClientCompletedCycle;
	protected vector m_BarrelStart;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		m_Enabled = !SCR_Global.IsEditMode() && System.IsCLIParam("altLifecycleTest");
		if (!m_Enabled)
			return;
		SetEventMask(owner, EntityEvent.FRAME);
		if (Replication.IsServer())
			Active = this;
		PrintFormat("[ALT-ARMED] server=%1", Replication.IsServer());
	}

	protected SCR_EditableEntityComponent Editable(IEntity entity)
	{
		return SCR_EditableEntityComponent.GetEditableEntity(entity);
	}

	protected void Observe(IEntity entity, string label)
	{
		RplComponent rpl;
		if (entity)
			rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
		if (!rpl)
		{
			PrintFormat("[ALT-OBSERVE] missingRpl=%1", label);
			return;
		}
		Check(rpl.Id().IsValid(), "replication_id_" + label);
		if (m_ObservedIds.Find(rpl.Id()) >= 0)
			return;
		m_ObservedIds.Insert(rpl.Id());
		m_ObservedLabels.Insert(label);
		Replication.BumpMe();
	}

	protected IEntity Spawn(ResourceName prefab, vector position, string label, IEntity logicalParent = null, bool retain = true)
	{
		Resource resource = Resource.Load(prefab);
		if (!resource || !resource.IsValid())
		{
			Check(false, "resource_" + label);
			return null;
		}
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity entity = GetGame().SpawnEntityPrefab(resource, GetOwner().GetWorld(), params);
		if (!entity)
		{
			Check(false, "spawn_" + label);
			return null;
		}
		entity.SetName("ALT_" + label + "_" + m_Cycle);
		if (retain)
			m_Scope.Track(entity, label);
		if (logicalParent)
		{
			SCR_EditableEntityComponent editable = Editable(entity);
			SCR_EditableEntityComponent parent = Editable(logicalParent);
			if (editable && parent)
			{
				editable.SetParentEntity(parent);
				Check(editable.GetParentEntity() == parent && !entity.GetParent(), "virtual_parent_" + label);
			}
			else
				Check(false, "editable_" + label);
		}
		Observe(entity, label);
		return entity;
	}

	protected void Check(bool condition, string label)
	{
		if (!condition)
			m_Failures++;
		PrintFormat("[ALT-CHECK] cycle=%1 phase=%2 check=%3 ok=%4", m_Cycle, m_Phase, label, condition);
	}

	protected void Phase(int phase)
	{
		m_Phase = phase;
		m_PhaseAge = 0;
		Replication.BumpMe();
		PrintFormat("[ALT-PHASE] cycle=%1 phase=%2 players=%3", m_Cycle, phase, GetGame().GetPlayerManager().GetPlayerCount());
	}

	protected void Build()
	{
		m_Cycle++;
		m_Scope = new ALT_OwnershipScope();
		m_ObservedIds.Clear();
		m_ObservedLabels.Clear();
		m_SeatStage = 0;
		m_Root = Spawn(LAYER, "128 1 128", "arena");
		m_Nested = Spawn(LAYER, "128 1 128", "structures", m_Root);
		Spawn(WALL, "133 1 135", "wall", m_Nested);
		m_Barrel = Spawn(BARREL, "137 2 130", "barrel", m_Nested);
		m_Vehicle = Spawn(VEHICLE, "144 2 132", "vehicle", m_Root);
		m_Group = SCR_AIGroup.Cast(Spawn(GROUP, "128 1 128", "group"));
		m_Walker = ChimeraCharacter.Cast(Spawn(CHARACTER, "120 1.2 127", "walker"));
		m_Leaver = ChimeraCharacter.Cast(Spawn(CHARACTER, "124 1.2 127", "leaver"));
		m_Casualty = ChimeraCharacter.Cast(Spawn(CHARACTER, "128 1.2 127", "casualty"));
		AddAgent(m_Walker);
		AddAgent(m_Leaver);
		AddAgent(m_Casualty);
		// The test group's interaction policy also permits a generic layer.
		if (m_Group && Editable(m_Root))
		{
			Editable(m_Group).SetParentEntity(Editable(m_Root));
			Check(Editable(m_Group).GetParentEntity() == Editable(m_Root), "group_layer_parent");
		}
		Spawn(PICKUP, "130 1.5 124", "loose_pickup");
		m_PhysicalRoot = Spawn(LAYER, "112 1 127", "physical_control_root");
		m_PhysicalControl = ChimeraCharacter.Cast(Spawn(CHARACTER, "112 1.2 127", "physical_control"));
		if (m_PhysicalRoot && m_PhysicalControl)
			m_PhysicalRoot.AddChild(m_PhysicalControl, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		if (!m_Unrelated)
			m_Unrelated = Spawn(BARREL, "152 1 125", "unrelated", null, false);
		else
			Observe(m_Unrelated, "unrelated");
		Phase(1);
	}

	protected void AddAgent(ChimeraCharacter character)
	{
		if (!character || !m_Group)
			return;
		AIControlComponent control = character.GetAIControlComponent();
		if (control && control.GetAIAgent())
			m_Group.AddAgent(control.GetAIAgent());
	}

	protected void Capture()
	{
		// Allow native loadout creation to finish before retaining inventory refs.
		array<IEntity> roots = {m_Walker, m_Leaver, m_Casualty, m_PhysicalControl, m_Vehicle};
		foreach (IEntity entity : roots)
			m_Scope.CaptureContents(entity, "contents");
		foreach (ALT_ObservedEntity record : m_Scope.Entries)
		{
			if (record.Entity && record.Entity.FindComponent(RplComponent))
				Observe(record.Entity, record.Label);
		}
		if (m_Walker)
		{
			m_WalkerStart = m_Walker.GetOrigin();
			Check(!m_Walker.GetParent(), "walker_no_physical_parent");
			Check(Editable(m_Walker).GetParentEntity() == Editable(m_Group), "walker_group_logical_parent");
		}
		if (m_PhysicalControl)
			m_ControlStart = m_PhysicalControl.GetOrigin();
		PrintFormat("[ALT-CONTENTS] cycle=%1 records=%2", m_Cycle, m_Scope.Entries.Count());
		Phase(2);
	}

	// Native controller input only; no character transforms, gravity overrides,
	// path teleportation, or movement assertions based on animated poses.
	void ApplyMovement(IEntity owner, CharacterControllerComponent controller)
	{
		if (owner != m_Walker && owner != m_PhysicalControl)
			return;
		controller.SetHeadingAngle(0);
		if (m_Phase == 2)
			controller.SetMovement(1, "0 0 1");
		else
			controller.SetMovement(0, "0 0 1");
	}

	protected void Mutate()
	{
		if (m_Walker)
		{
			float moved = vector.Distance(m_WalkerStart, m_Walker.GetOrigin());
			Check(moved > 3 && !m_Walker.GetCharacterController().IsFalling(), "logical_character_moves_grounded");
			if (m_PhysicalControl)
				PrintFormat("[ALT-MOVEMENT] virtual=%1 physical=%2 virtualFalling=%3 physicalFalling=%4", moved, vector.Distance(m_ControlStart, m_PhysicalControl.GetOrigin()), m_Walker.GetCharacterController().IsFalling(), m_PhysicalControl.GetCharacterController().IsFalling());
		}
		if (m_Leaver && m_Group)
		{
			m_Group.RemoveAgent(m_Leaver.GetAIControlComponent().GetAIAgent());
			PrintFormat("[ALT-LEFT-GROUP] logicalParent=%1 physicalParent=%2", Editable(m_Leaver).GetParentEntity(), m_Leaver.GetParent());
		}
		if (m_Casualty)
		{
			BaseWeaponManagerComponent weapons = m_Casualty.GetCharacterController().GetWeaponManagerComponent();
			array<WeaponSlotComponent> slots = {};
			weapons.GetWeaponsSlots(slots);
			foreach (WeaponSlotComponent slot : slots)
			{
				if (!slot.GetWeaponEntity())
					continue;
				m_DroppedWeapon = slot.GetWeaponEntity();
				m_Scope.CaptureContents(m_DroppedWeapon, "dropped_weapon");
				Observe(m_DroppedWeapon, "dropped_weapon");
				m_Casualty.GetCharacterController().DropWeapon(slot);
				break;
			}
			m_Casualty.GetCharacterController().ForceDeath();
		}
		if (m_Barrel && m_Barrel.GetPhysics())
		{
			m_BarrelStart = m_Barrel.GetOrigin();
			m_Barrel.GetPhysics().SetVelocity("3 2 0");
		}
		Phase(3);
	}

	protected void SeatCycle()
	{
		if (!m_Walker || !m_Vehicle)
			return;
		CompartmentAccessComponent access = m_Walker.GetCompartmentAccessComponent();
		CarControllerComponent car = CarControllerComponent.Cast(m_Vehicle.FindComponent(CarControllerComponent));
		if (!access || !car || !car.GetPilotCompartmentSlot())
			return;
		if (m_SeatStage == 0 && m_PhaseAge > 2)
		{
			int entryDoor = car.GetPilotCompartmentSlot().PickDoorIndexForPoint(m_Walker.GetOrigin());
			Check(access.GetInVehicle(m_Vehicle, car.GetPilotCompartmentSlot(), true, entryDoor, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false), "seat_entry_requested");
			m_SeatStage = 1;
		}
		else if (m_SeatStage == 1 && m_PhaseAge > 5)
		{
			Check(access.IsInCompartment(), "seat_entered");
			int exitDoor = car.GetPilotCompartmentSlot().PickDoorIndexForPoint(m_Walker.GetOrigin());
			Check(access.GetOutVehicle(EGetOutType.ANIMATED, exitDoor, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false), "seat_exit_requested");
			m_SeatStage = 2;
		}
		else if (m_SeatStage == 2 && m_PhaseAge > 12)
		{
			Check(!access.IsInCompartment(), "seat_exited");
			Check(m_Barrel && vector.Distance(m_BarrelStart, m_Barrel.GetOrigin()) > 1, "dynamic_barrel_moved");
			m_SeatStage = 3;
		}
	}

	protected void DeleteNativeRoot()
	{
		IEntity droppedParent;
		if (m_DroppedWeapon)
			droppedParent = m_DroppedWeapon.GetParent();
		Check(m_DroppedWeapon && !droppedParent, "weapon_dropped");
		Check(m_Casualty && m_Casualty.GetCharacterController().IsDead(), "casualty_dead");
		Check(m_SeatStage == 3, "seat_cycle_completed");
		if (!Editable(m_Root))
		{
			Check(false, "native_root_missing");
			m_Scope.Dispose();
			Phase(4);
			return;
		}
		PrintFormat("[ALT-BEFORE-DELETE] cycle=%1 logicalChildren=%2 records=%3 droppedParent=%4", m_Cycle, Editable(m_Root).GetChildrenCount(), m_Scope.CountSurvivors(), droppedParent);
		Check(Editable(m_Root).Delete(), "native_delete_accepted");
		// First cycle measures the native cascade alone. Later cycles dispose the
		// retained scope immediately, as an actual match would.
		if (m_Cycle > 1)
		{
			m_Scope.Dispose();
			m_Scope.Dispose();
		}
		Phase(4);
	}

	protected void DisposeRemaining()
	{
		PrintFormat("[ALT-NATIVE-RESULT] cycle=%1 remaining=%2 rootAlive=%3", m_Cycle, m_Scope.CountSurvivors(true), m_Root != null);
		m_Scope.Dispose();
		m_Scope.Dispose();
		// A stale producer completing after Closing must be rejected at adoption.
		IEntity late = Spawn(PICKUP, "130 1.5 124", "late_completion", null, false);
		m_Scope.Track(late, "late_completion");
		Phase(5);
	}

	protected void CompleteCycle()
	{
		Check(m_Scope.CountSurvivors(true) == 0, "scope_empty");
		Check(m_Unrelated && !m_Unrelated.IsDeleted(), "unrelated_survives");
		if (m_Cycle >= 3)
		{
			PrintFormat("[ALT-RESULT] cycles=%1 failures=%2 players=%3", m_Cycle, m_Failures, GetGame().GetPlayerManager().GetPlayerCount());
			Phase(6);
		}
		else
			Build();
	}

	protected void Sample()
	{
		int ownedRemaining;
		bool unrelatedPresent;
		for (int i = 0; i < m_ObservedIds.Count(); i++)
		{
			RplComponent rpl = RplComponent.Cast(Replication.FindItem(m_ObservedIds[i]));
			IEntity entity;
			if (rpl)
				entity = rpl.GetEntity();
			string label = m_ObservedLabels[i];
			if (!entity)
			{
				PrintFormat("[ALT-SAMPLE] server=%1 cycle=%2 phase=%3 label=%4 exists=0", Replication.IsServer(), m_Cycle, m_Phase, label);
				continue;
			}
			if (label == "unrelated")
				unrelatedPresent = true;
			else
				ownedRemaining++;
			ChimeraCharacter character = ChimeraCharacter.Cast(entity);
			bool falling;
			if (character)
				falling = character.GetCharacterController().IsFalling();
			SCR_EditableEntityComponent editable = Editable(entity);
			IEntity parent;
			if (editable && editable.GetParentEntity())
				parent = editable.GetParentEntity().GetOwner();
			PrintFormat("[ALT-SAMPLE] server=%1 cycle=%2 phase=%3 label=%4 exists=1 pos=%5 physical=%6 logical=%7 falling=%8 rpl=%9", Replication.IsServer(), m_Cycle, m_Phase, label, entity.GetOrigin(), entity.GetParent() != null, parent != null, falling, m_ObservedIds[i]);
		}
		if (!Replication.IsServer() && m_Phase == 5)
		{
			PrintFormat("[ALT-CLIENT-CLEANUP] cycle=%1 remaining=%2 unrelated=%3 observed=%4", m_Cycle, ownedRemaining, unrelatedPresent, m_ObservedIds.Count());
			if (ownedRemaining == 0 && unrelatedPresent)
				m_ClientCompletedCycle = m_Cycle;
		}
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_Enabled)
			return;
		m_Age += timeSlice;
		m_PhaseAge += timeSlice;
		m_LogAge += timeSlice;
		if (m_LogAge >= 3 && m_Cycle > 0)
		{
			m_LogAge = 0;
			Sample();
		}
		if (!Replication.IsServer())
			return;
		if (m_Phase == 3)
			SeatCycle();
		if (m_Phase == 0 && m_Age > 8 && GetGame().GetPlayerManager().GetPlayerCount() > 0)
			Build();
		else if (m_Phase == 1 && m_PhaseAge > 3)
			Capture();
		else if (m_Phase == 2 && m_PhaseAge > 8)
			Mutate();
		else if (m_Phase == 3 && m_PhaseAge > 15)
			DeleteNativeRoot();
		else if (m_Phase == 4 && m_PhaseAge > 6)
			DisposeRemaining();
		else if (m_Phase == 5 && m_PhaseAge > 6)
			CompleteCycle();
	}

	override void OnDelete(IEntity owner)
	{
		if (Active == this)
			Active = null;
		super.OnDelete(owner);
	}
}

// This addon is a standalone diagnostic project. Only its two named probe
// actors receive controller input; clients and ordinary player bodies do not.
modded class SCR_CharacterControllerComponent
{
	override protected void OnApplyControls(IEntity owner, float timeSlice)
	{
		super.OnApplyControls(owner, timeSlice);
		if (ALT_LifecycleProbeComponent.Active)
			ALT_LifecycleProbeComponent.Active.ApplyMovement(owner, this);
	}
}
