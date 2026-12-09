[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Cable fitting health and reset. Configure startup pairing and rope length on the parent mooring point.")]
class PM_CableFittingComponentClass : PM_FittingComponentClass {}

class PM_CableFittingComponent : PM_FittingComponent
{
	override protected void StartReset()
	{
		IEntity entity = GetOwner().GetParent();
		while (entity && !entity.IsDeleted())
		{
			PM_MooringComponent mooring = PM_MooringComponent.Cast(entity.FindComponent(PM_MooringComponent));
			if (mooring)
			{
				if (!mooring.ResetLine(GetOwner()))
					FinishReset(false);
				return;
			}
			entity = entity.GetParent();
		}
		FinishReset(false);
	}
}
