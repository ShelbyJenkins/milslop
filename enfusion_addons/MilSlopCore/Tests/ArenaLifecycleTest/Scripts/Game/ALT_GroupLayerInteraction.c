// Preserve the native group/vehicle interactions and also permit a logical
// arena layer. Vanilla SCR_EditableGroupInteraction rejects generic parents.
[BaseContainerProps()]
class ALT_GroupLayerInteraction : SCR_EditableGroupInteraction
{
	override bool CanSetParent(EEditableEntityType parentType, EEditableEntityFlag parentFlags, EEditableEntityInteractionFlag interactionFlags = int.MAX)
	{
		if (super.CanSetParent(parentType, parentFlags, interactionFlags))
			return true;
		return parentType == EEditableEntityType.GENERIC && (parentFlags & EEditableEntityFlag.LAYER) != 0;
	}
}
