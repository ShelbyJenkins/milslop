// Installed only in the disposable native validation addon.
modded class TW_FlareEffectComponent
{
	static ref array<IEntity> TW_Instances = {};

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		TW_Instances.Insert(owner);
	}

	int TW_LightCount()
	{
		if (!m_aLights) return 0;
		return m_aLights.Count();
	}

	float TW_Intensity() { return m_fCurLV; }
	vector TW_Color() { return Vector(m_Color.R(), m_Color.G(), m_Color.B()); }
	vector TW_LightColor() { return Vector(m_LightColor.R(), m_LightColor.G(), m_LightColor.B()); }
}
