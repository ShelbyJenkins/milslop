[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer/Testing", description: "Optional manual compartment damage and water controls. Engine damage also drives its bound native engine hitzone; the override does not directly change native Hull HP.")]
class CBM_FloodCompartmentTestComponentClass : ScriptComponentClass {}

//! Add to the boat root and select its compartment slot. The owning boat reads
//! this component on its authoritative fixed tick; it has no events or replication of its own.
//! Engine damage mirrors to a bound native engine hitzone without directly changing Hull HP.
class CBM_FloodCompartmentTestComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.EditBox, "Compartment slot controlled by this test component.", params: "0 inf 1")]
	protected int m_iSlot;

	int GetSlot() { return m_iSlot; }

	[Attribute("0", UIWidgets.CheckBox, "Hold the entered compartment damage while the hull is alive. For a bound Engine region this also drives native engine health. Hull HP is not directly changed. Overtopping still applies unless water is held. Native destruction overrides these controls.", category: "Manual flooding test")]
	protected bool m_bEnabled;

	[Attribute("0", UIWidgets.EditBox, "Compartment damage percent, held while enabled. A bound Engine hitzone mirrors the remaining health, so 100 disables the engine even with no water. Zero seals the room and permits drainage even underwater. Overtopping can fill above this target. Hull HP is not directly changed.", params: "0 100 1", category: "Manual flooding test")]
	protected float m_fDamagePercent;

	[Attribute("0", UIWidgets.EditBox, "Starting water percent, not a minimum or target. Engine water can block propulsion without changing mechanical health. With holding off, excess water drains toward Damage Percent while the opening is dry. Native destruction retains this water and fills the remainder.", params: "0 100 1", category: "Manual flooding test")]
	protected float m_fWaterPercent;

	[Attribute("0", UIWidgets.CheckBox, "Keep water exactly at Water Percent while enabled and the hull is alive. Held Hull water applies weight; held Engine water can block propulsion and adds no weight. Uncheck to resume fill/drain and overtopping. This does not override air starvation. Native destruction releases the hold.", category: "Manual flooding test")]
	protected bool m_bHoldWaterLevel;

	protected bool m_bWasEnabled;
	protected float m_fPreviousWaterPercent;

	bool IsEnabled() { return m_bEnabled; }
	float GetDamagePercent() { return Math.Clamp(m_fDamagePercent, 0, 100); }
	float GetWaterPercent() { return Math.Clamp(m_fWaterPercent, 0, 100); }
	bool GetHoldWaterLevel() { return m_bHoldWaterLevel; }

	//! Runtime control for local/server testing. It changes only this controller's inputs;
	//! the authoritative flooding component applies them on its next fixed tick, including
	//! mirroring Engine damage to its bound native hitzone without directly changing Hull HP.
	void Configure(bool enabled, float damagePercent, float waterPercent, bool holdWater)
	{
		m_bEnabled = enabled;
		m_fDamagePercent = Math.Clamp(damagePercent, 0, 100);
		m_fWaterPercent = Math.Clamp(waterPercent, 0, 100);
		m_bHoldWaterLevel = holdWater;
		if (!enabled)
			m_bWasEnabled = false;
	}

	//! Damage/water are normalized fractions. Water is seeded once on enable, reseeded
	//! when its entered value changes, or written every tick while explicitly held.
	bool ReadState(out float damage, out float water, out bool writeWater, out bool holdWater)
	{
		damage = 0;
		water = 0;
		writeWater = false;
		holdWater = false;
		if (!m_bEnabled)
		{
			m_bWasEnabled = false;
			return false;
		}

		float waterPercent = GetWaterPercent();
		damage = GetDamagePercent() * 0.01;
		water = waterPercent * 0.01;
		holdWater = m_bHoldWaterLevel;
		writeWater = !m_bWasEnabled || waterPercent != m_fPreviousWaterPercent || holdWater;
		m_bWasEnabled = true;
		m_fPreviousWaterPercent = waterPercent;
		return true;
	}
}
