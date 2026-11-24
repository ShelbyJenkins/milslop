[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Lights a separate dash switch while its Physics Moorings anchor is lowered.")]
class CBM_AnchorIndicatorComponentClass : ScriptGameComponentClass {}

//! Local presentation reads the assembly's replicated state, including on remote boats and late join.
class CBM_AnchorIndicatorComponent : ScriptGameComponent
{
	[Attribute("", UIWidgets.EditBox, "Boat-local Anchor Id of the operated assembly whose lowered state this switch displays.")]
	protected string m_sAnchorId;

	[Attribute("5", UIWidgets.EditBox, "Emissive multiplier while lowered. Zero disables the glow; the switch stays dark while stowed.", params: "0 1000 1")]
	protected int m_iLitMultiplier;

	protected ParametricMaterialInstanceComponent m_Material;
	protected float m_fUntilRefresh;
	protected int m_iShownMultiplier = -1;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		m_Material = ParametricMaterialInstanceComponent.Cast(owner.FindComponent(ParametricMaterialInstanceComponent));
		if (!m_Material)
			return;

		m_Material.SetEmissiveColor(Color.FromRGBA(255, 128, 51, 255).PackToInt());
		owner.SetFlags(EntityFlags.ACTIVE);
		SetEventMask(owner, EntityEvent.FRAME);
	}

	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fUntilRefresh -= timeSlice;
		if (m_fUntilRefresh > 0)
			return;
		m_fUntilRefresh = 0.1;

		// Slot ancestry arrives after initialisation. Resolving afresh also handles removal/reparenting.
		IEntity boat = PM_BoatAnchorComponent.FindBoatBody(owner.GetParent());
		PM_BoatAnchorComponent anchor = PM_BoatAnchorComponent.FindOnBoat(boat, m_sAnchorId);
		int multiplier = 0;
		if (anchor && anchor.IsDeployed())
			multiplier = Math.ClampInt(m_iLitMultiplier, 0, 1000);
		if (multiplier == m_iShownMultiplier)
			return;

		m_Material.SetEmissiveMultiplier(multiplier);
		m_iShownMultiplier = multiplier;
	}
}
