[ComponentEditorProps(category: "GameScripted/ArcadeTrackProps", description: "Draws the owner's mesh at one LOD at every distance.")]
class AA_FixedLODComponentClass : ScriptComponentClass
{
}

class AA_FixedLODComponent : ScriptComponent
{
	[Attribute("-1", UIWidgets.Auto, "Mesh LOD drawn at every distance; -1 keeps automatic selection.")]
	protected int m_iLOD;

	override void OnPostInit(IEntity owner)
	{
		owner.SetFixedLOD(m_iLOD);
	}
}
