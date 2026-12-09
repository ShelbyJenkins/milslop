// Cosmetic only. Equipped clothing, headgear and armor keep their original meshes,
// camo textures, inventories and protection. Team/UI colors are independent.
[BaseContainerProps(configRoot: true)]
class MS_UniformTintSettings
{
	[Attribute("1 1 1 1", UIWidgets.ColorPicker, "Shared albedo multiplier for jackets, trousers, headgear and body armor.")]
	ref Color m_Color;
}

class MS_TintedUniform
{
	IEntity m_Entity;
	int m_iOriginalColor;
	int m_iAppliedColor;

	void Restore()
	{
		if (!m_Entity || m_Entity.IsDeleted())
			return;
		ParametricMaterialInstanceComponent material = ParametricMaterialInstanceComponent.Cast(
			m_Entity.FindComponent(ParametricMaterialInstanceComponent));
		// Do not overwrite a later color owner (for example warm-up identity).
		if (material && material.GetColor() == m_iAppliedColor)
			material.SetColor(m_iOriginalColor);
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Applies a shared cosmetic tint to this character's clothing, headgear and body armor.")]
class MS_UniformTintComponentClass : ScriptComponentClass
{
}

class MS_UniformTintComponent : ScriptComponent
{
	[Attribute("", UIWidgets.Object, "Shared uniform tint settings; does not change faction/UI color.")]
	protected ref MS_UniformTintSettings m_Tint;

	protected SCR_CharacterInventoryStorageComponent m_Storage;
	protected BaseLoadoutManagerComponent m_Loadout;
	protected ref array<ref MS_TintedUniform> m_aUniforms = {};
	protected bool m_bTintEnabled = true;
	protected bool m_bDeleted;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!GetGame().InPlayMode())
			return;
		m_Storage = SCR_CharacterInventoryStorageComponent.Cast(owner.FindComponent(SCR_CharacterInventoryStorageComponent));
		m_Loadout = BaseLoadoutManagerComponent.Cast(owner.FindComponent(BaseLoadoutManagerComponent));
		if (!m_Tint || !m_Tint.m_Color || !m_Storage || !m_Loadout)
		{
			Print("MS_UNIFORM_TINT event=configuration_missing", LogLevel.ERROR);
			return;
		}
		// Each peer derives appearance from the replicated equipped items. No
		// authority-only RPC can be missed by a late joiner. Native uniforms
		// reapply material-instance properties when their worn mesh changes.
		m_Loadout.m_OnLoadoutChangedInvoker.Insert(OnLoadoutChanged);
		GetGame().GetCallqueue().CallLater(RefreshUniforms, 100, false);
		GetGame().GetCallqueue().CallLater(RefreshUniforms, 1000, false);
	}

	protected void OnLoadoutChanged(BaseLoadoutManagerComponent sender)
	{
		// Release removed items now, then let the native loadout finish before
		// coloring newly equipped ones. Ordinary stock characters stay stock.
		ReleaseUnequipped();
		GetGame().GetCallqueue().Remove(RefreshUniforms);
		GetGame().GetCallqueue().CallLater(RefreshUniforms, 100, false);
	}

	protected void ReleaseUnequipped()
	{
		if (!m_Storage)
			return;
		IEntity jacket = m_Storage.GetClothFromArea(LoadoutJacketArea);
		IEntity pants = m_Storage.GetClothFromArea(LoadoutPantsArea);
		IEntity headgear = m_Storage.GetClothFromArea(LoadoutHeadCoverArea);
		IEntity armor = m_Storage.GetClothFromArea(LoadoutArmoredVestSlotArea);
		for (int i = m_aUniforms.Count() - 1; i >= 0; i--)
		{
			MS_TintedUniform uniform = m_aUniforms[i];
			if (m_bTintEnabled && (uniform.m_Entity == jacket || uniform.m_Entity == pants
				|| uniform.m_Entity == headgear || uniform.m_Entity == armor))
				continue;
			uniform.Restore();
			m_aUniforms.Remove(i);
		}
	}

	protected void RefreshUniforms()
	{
		if (m_bDeleted || !m_Storage || !m_Tint || !m_Tint.m_Color)
			return;
		ReleaseUnequipped();
		if (!m_bTintEnabled)
			return;
		TintUniform(m_Storage.GetClothFromArea(LoadoutJacketArea));
		TintUniform(m_Storage.GetClothFromArea(LoadoutPantsArea));
		TintUniform(m_Storage.GetClothFromArea(LoadoutHeadCoverArea));
		TintUniform(m_Storage.GetClothFromArea(LoadoutArmoredVestSlotArea));
	}

	protected void TintUniform(IEntity garment)
	{
		if (!garment || garment.IsDeleted())
			return;
		ParametricMaterialInstanceComponent material = ParametricMaterialInstanceComponent.Cast(
			garment.FindComponent(ParametricMaterialInstanceComponent));
		if (!material)
			return;
		foreach (MS_TintedUniform existing : m_aUniforms)
		{
			if (existing.m_Entity != garment)
				continue;
			material.SetColor(existing.m_iAppliedColor);
			return;
		}
		MS_TintedUniform uniform = new MS_TintedUniform();
		uniform.m_Entity = garment;
		uniform.m_iOriginalColor = material.GetColor();
		uniform.m_iAppliedColor = m_Tint.m_Color.PackToInt();
		m_aUniforms.Insert(uniform);
		material.SetColor(uniform.m_iAppliedColor);
	}

	// Local appearance switch for the attended A/B preview; production uses
	// the prefab's shared settings on every peer, never this local override.
	void SetTintEnabled(bool enabled)
	{
		m_bTintEnabled = enabled;
		RefreshUniforms();
	}

	int GetTintedUniformCount() { return m_aUniforms.Count(); }

	override void OnDelete(IEntity owner)
	{
		m_bDeleted = true;
		if (GetGame())
			GetGame().GetCallqueue().Remove(RefreshUniforms);
		if (m_Loadout)
			m_Loadout.m_OnLoadoutChangedInvoker.Remove(OnLoadoutChanged);
		foreach (MS_TintedUniform uniform : m_aUniforms)
			uniform.Restore();
		m_aUniforms.Clear();
		m_Loadout = null;
		m_Storage = null;
		super.OnDelete(owner);
	}
}
