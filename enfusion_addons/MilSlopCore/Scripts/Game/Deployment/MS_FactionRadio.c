modded class SCR_InventoryStorageManagerComponent
{
	bool m_bMS_FactionRadioIssued;

	void MS_IssueFactionRadio_S()
	{
		if (m_bMS_FactionRadioIssued)
			return;
		MS_FactionDefinition faction = MS_FactionDefinition.Cast(SCR_Faction.GetEntityFaction(GetOwner()));
		if (!faction || faction.m_rPlayerRadio.IsEmpty())
			return;

		// Possession can return a player to this same inventory after a disconnect.
		m_bMS_FactionRadioIssued = true;
		array<IEntity> radios = {};
		FindItemsWithComponents(radios, {SCR_RadioComponent}, EStoragePurpose.PURPOSE_ANY);
		IEntity previous;
		foreach (IEntity carried : radios)
		{
			if (carried.GetPrefabData().GetPrefabName() == faction.m_rPlayerRadio)
				return;
			if (SCR_RadioComponent.Cast(carried.FindComponent(SCR_RadioComponent)).GetType() == EGadgetType.RADIO)
				previous = carried;
		}
		MS_FactionRadioIssue issue = new MS_FactionRadioIssue();
		issue.Insert(this, faction.m_rPlayerRadio, previous);
	}
}

class MS_FactionRadioIssue : ScriptedInventoryOperationCallback
{
	protected SCR_InventoryStorageManagerComponent m_Inventory;
	protected IEntity m_Previous;

	void Insert(SCR_InventoryStorageManagerComponent inventory, ResourceName prefab, IEntity previous)
	{
		m_Inventory = inventory;
		m_Previous = previous;
		InventoryStorageSlot slot;
		if (previous)
			slot = InventoryItemComponent.Cast(previous.FindComponent(InventoryItemComponent)).GetParentSlot();
		BaseInventoryStorageComponent storage;
		int slotId = -1;
		if (slot && inventory.CanInsertResourceInStorage(prefab, slot.GetStorage(), slot.GetID()))
		{
			storage = slot.GetStorage();
			slotId = slot.GetID();
		}
		if (!inventory.TrySpawnPrefabToStorage(prefab, storage, slotId, cb: this))
			OnFailed();
	}

	override protected void OnComplete()
	{
		if (m_Inventory && m_Previous && m_Inventory.Contains(m_Previous))
			m_Inventory.TryDeleteItem(m_Previous);
	}

	override protected void OnFailed()
	{
		if (!m_Inventory || !m_Inventory.m_bMS_FactionRadioIssued)
			return;
		m_Inventory.m_bMS_FactionRadioIssued = false;
		PrintFormat("Mil Slop: could not issue the faction radio to %1", m_Inventory.GetOwner(), level: LogLevel.WARNING);
	}
}
