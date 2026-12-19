[ComponentEditorProps(category: "GameScripted/TrackProps", description: "Lets a top tire move independently of its stack.")]
class MS_StackTopTireComponentClass : ScriptComponentClass {}

class MS_StackTopTireComponent : ScriptComponent
{
	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode(owner)) return;
		TP_TireActivity.Register(owner);
		GetGame().GetCallqueue().CallLater(ReleaseTransform);
	}

	override void OnDelete(IEntity owner)
	{
		TP_TireActivity.Unregister(owner);
		if (GetGame())
			GetGame().GetCallqueue().Remove(ReleaseTransform);
	}

	protected void ReleaseTransform()
	{
		IEntity tire = GetOwner();
		IEntity parent = tire.GetParent();
		if (!parent)
			return;

		// Prefab placement needs AutoTransform. Keep the hierarchy for cleanup once physics takes over.
		parent.RemoveChild(tire, true);
		parent.AddChild(tire, -1, EAddChildFlags.RECALC_LOCAL_TRANSFORM);
	}
}
