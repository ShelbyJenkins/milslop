class OPZO_GarmentSwap : ScriptedInventoryOperationCallback
{
	protected InventoryStorageManagerComponent m_Inventory;
	protected BaseInventoryStorageComponent m_Slots;
	protected OPZO_GarmentReplacedInvoker m_OnReplaced;
	protected ref array<ResourceName> m_aGarments;
	protected ref array<IEntity> m_aContents = {};
	protected int m_iNextGarment;
	protected IEntity m_Worn;
	protected IEntity m_Garment;
	protected BaseInventoryStorageComponent m_OldPockets;
	protected bool m_bMovingContents;

	static void Start(IEntity character, array<ResourceName> garments, OPZO_GarmentReplacedInvoker onReplaced)
	{
		if (!garments || garments.IsEmpty())
			return;

		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(
			character.FindComponent(SCR_InventoryStorageManagerComponent)
		);
		if (!inventory || !inventory.GetCharacterStorage())
			return;

		OPZO_GarmentSwap swap = new OPZO_GarmentSwap();
		swap.m_Inventory = inventory;
		swap.m_Slots = inventory.GetCharacterStorage();
		swap.m_OnReplaced = onReplaced;
		swap.m_aGarments = garments;
		swap.NextGarment();
	}

	// True once the character wears no other fit of these garments.
	static bool IsWearing(IEntity character, array<ResourceName> garments)
	{
		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(
			character.FindComponent(SCR_InventoryStorageManagerComponent)
		);
		if (!garments || !inventory || !inventory.GetCharacterStorage())
			return true;

		foreach (ResourceName name : garments)
		{
			Resource garment = Resource.Load(name);
			if (!garment || !garment.IsValid())
				return false;

			int slot;
			if (FindReplaced(inventory.GetCharacterStorage(), garment.GetResource().ToBaseContainer(), slot))
				return false;
		}
		return true;
	}

	protected static IEntity FindReplaced(BaseInventoryStorageComponent slots, BaseContainer prefab, out int slot)
	{
		BaseContainer parent = prefab.GetAncestor();
		if (!parent)
			return null;

		for (int i = 0; i < slots.GetSlotsCount(); i++)
		{
			IEntity worn = slots.Get(i);
			if (!worn || !worn.GetPrefabData())
				continue;

			BaseContainer wornPrefab = worn.GetPrefabData().GetPrefab();
			if (!wornPrefab || wornPrefab == prefab)
				continue;
			if (wornPrefab != parent && (wornPrefab.GetAncestor() != parent ||
				!OPZO_BodyIdentityComponent.IsRegisteredGarment(worn.GetPrefabData().GetPrefabName())))
				continue;

			slot = i;
			return worn;
		}
		return null;
	}

	protected void NextGarment()
	{
		while (m_Inventory && m_Slots && m_iNextGarment < m_aGarments.Count())
		{
			Resource garment = Resource.Load(m_aGarments[m_iNextGarment++]);
			if (!garment || !garment.IsValid())
				continue;

			int slot;
			m_Worn = FindReplaced(m_Slots, garment.GetResource().ToBaseContainer(), slot);
			if (!m_Worn)
				continue;

			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			m_Worn.GetWorldTransform(params.Transform);
			m_Garment = GetGame().SpawnEntityPrefab(garment, m_Worn.GetWorld(), params);
			m_bMovingContents = false;
			if (m_Garment && m_Inventory.TryReplaceItem(m_Garment, m_Slots, slot, this))
				return;

			DiscardReplacement();
		}
	}

	override protected void OnComplete()
	{
		if (!m_bMovingContents)
		{
			m_bMovingContents = true;
			if (m_OnReplaced && m_Worn && m_Garment)
				m_OnReplaced.Invoke(m_Worn, m_Garment);
			m_OldPockets = GetPockets(m_Worn);
			if (m_OldPockets)
				m_OldPockets.GetAll(m_aContents);
		}

		MoveNextItem();
	}

	override protected void OnFailed()
	{
		if (m_bMovingContents)
		{
			MoveNextItem();
			return;
		}

		DiscardReplacement();
		NextGarment();
	}

	protected void MoveNextItem()
	{
		BaseInventoryStorageComponent pockets = GetPockets(m_Garment);
		InventoryItemComponent oldItem;
		if (m_Worn)
			oldItem = InventoryItemComponent.Cast(m_Worn.FindComponent(InventoryItemComponent));
		bool dropped = oldItem && !oldItem.GetParentSlot();
		bool stillWorn = pockets && m_Slots && m_Slots.Contains(m_Garment);
		while (dropped && stillWorn && m_Inventory && m_OldPockets && !m_aContents.IsEmpty())
		{
			int last = m_aContents.Count() - 1;
			IEntity item = m_aContents[last];
			m_aContents.Remove(last);
			if (item && m_OldPockets.Contains(item) && m_Inventory.TryMoveItemToStorage(item, pockets, -1, this))
				return;
		}

		m_aContents.Clear();
		// Leave anything the new pockets could not hold in the dropped garment.
		if (dropped && (!m_OldPockets || m_OldPockets.GetAll(m_aContents) == 0))
			SCR_EntityHelper.DeleteEntityAndChildren(m_Worn);
		m_aContents.Clear();
		NextGarment();
	}

	protected static BaseInventoryStorageComponent GetPockets(IEntity garment)
	{
		if (!garment)
			return null;
		return BaseInventoryStorageComponent.Cast(garment.FindComponent(BaseInventoryStorageComponent));
	}

	protected void DiscardReplacement()
	{
		PrintFormat("OPZO: could not replace garment %1 with %2", m_Worn, m_Garment, level: LogLevel.ERROR);
		if (m_Garment)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Garment);
	}
}
