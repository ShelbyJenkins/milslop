class CBM_OpenToolboxAction : SCR_OpenStorageAction
{
#ifndef DISABLE_INVENTORY
	override protected void PerformActionInternal(SCR_InventoryStorageManagerComponent manager, IEntity pOwnerEntity, IEntity pUserEntity)
	{
		CharacterVicinityComponent vicinity = CharacterVicinityComponent.Cast(pUserEntity.FindComponent(CharacterVicinityComponent));
		BaseInventoryStorageComponent storage = BaseInventoryStorageComponent.Cast(m_Item);
		if (!vicinity || !storage)
			return;

		// Ship-mounted boxes can be absent from the player's vicinity list.
		vicinity.SetItemOfInterest(pOwnerEntity);
		manager.OpenInventory();

		SCR_InventoryMenuUI menu = SCR_InventoryMenuUI.GetInventoryMenu();
		if (menu)
			menu.OpenStorageAsContainer(storage);
	}
#endif
}
