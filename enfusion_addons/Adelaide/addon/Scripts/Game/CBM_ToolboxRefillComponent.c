[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Keeps one stock wrench and two bandages in this toolbox, checking every 30 seconds on the server. Uses native inventory spawning without supply costs.")]
class CBM_ToolboxRefillComponentClass : ScriptComponentClass {}

class CBM_ToolboxRefillComponent : ScriptComponent
{
	static const ResourceName WRENCH = "{33B2DFDCD0EBA3DB}Prefabs/Items/Equipment/Kits/RepairKit_01/RepairKit_01_wrench.et";

	static const ResourceName BANDAGE = "{A81F501D3EF6F38E}Prefabs/Items/Medicine/FieldDressing_01/FieldDressing_US_01.et";

	protected BaseInventoryStorageComponent m_Storage;
	protected InventoryStorageManagerComponent m_Manager;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (!GetGame().InPlayMode() || !Replication.IsServer())
			return;

		m_Storage = BaseInventoryStorageComponent.Cast(owner.FindComponent(BaseInventoryStorageComponent));
		m_Manager = InventoryStorageManagerComponent.Cast(owner.FindComponent(InventoryStorageManagerComponent));
		if (!m_Storage || !m_Manager)
			return;

		// The authored inventory slots supply the initial wrench and bandages.
		GetGame().GetCallqueue().CallLater(Refill, 30000, true);
	}

	protected void Refill()
	{
		if (!Replication.IsServer() || !m_Storage || !m_Manager)
			return;

		array<IEntity> items = {};
		m_Storage.GetAll(items, false);
		int wrenches;
		int bandages;
		foreach (IEntity item : items)
		{
			if (!item || !item.GetPrefabData())
				continue;

			ResourceName prefab = item.GetPrefabData().GetPrefabName();
			if (prefab == WRENCH)
				wrenches++;
			else if (prefab == BANDAGE)
				bandages++;
		}

		// Top up each item independently, retaining anything players returned.
		// Native inventory handles insertion and replication. A full box retries
		// next tick; it never ejects or deletes a player's stored items.
		if (wrenches < 1)
			m_Manager.TrySpawnPrefabToStorage(WRENCH, m_Storage);
		if (bandages < 2)
			m_Manager.TrySpawnPrefabToStorage(BANDAGE, m_Storage, -1, EStoragePurpose.PURPOSE_ANY, null, 2 - bandages);
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(Refill);
		super.OnDelete(owner);
	}
}
