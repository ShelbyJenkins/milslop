[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Select a boat-mounted fitting in the hierarchy before moving it. Prevents accidental selection while placing the boat.")]
class PM_FittingEditorComponentClass : ScriptComponentClass
{
#ifdef WORKBENCH
	static override bool _WB_ShouldShowBoundBox(WorldEditorAPI api, IEntityComponentSource compSrc, IEntitySource entSrc)
	{
		return api.IsEntitySelectedAsMain(entSrc);
	}
#endif
}

class PM_FittingEditorComponent : ScriptComponent
{
#ifdef WORKBENCH
	override bool _WB_CanSelect(IEntity owner, IEntitySource src)
	{
		if (!PM_OperatedCableComponent.FindBoatBody(owner.GetParent()))
			return true;
		WorldEditorAPI api = GenericEntity.Cast(owner)._WB_GetEditorAPI();
		return api && api.IsEntitySelectedAsMain(src);
	}
#endif
}
