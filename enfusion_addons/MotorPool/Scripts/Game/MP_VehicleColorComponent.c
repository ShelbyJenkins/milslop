[ComponentEditorProps(category: "GameScripted/MotorPool", description: "Replicates an optional vehicle color. Override ApplyColor in the vehicle's add-on to change its appearance.")]
class MP_VehicleColorComponentClass : ScriptComponentClass {}

class MP_VehicleColorComponent : ScriptComponent
{
	// Zero means the prefab's original appearance; assigned colors use opaque ARGB.
	[RplProp(onRplName: "OnColorReplicated")]
	protected int m_iPackedColor;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && m_iPackedColor != 0)
			ApplyColor(m_iPackedColor);
	}

	// Only the replication authority may assign a color, regardless of who drives.
	bool SetColor(int packedColor)
	{
		IEntity owner = GetOwner();
		if (!owner || owner.IsDeleted())
			return false;

		RplComponent replication = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!replication || replication.IsProxy())
			return false;
		if (m_iPackedColor == packedColor)
			return true;

		m_iPackedColor = packedColor;
		Replication.BumpMe();
		ApplyColor(m_iPackedColor);
		return true;
	}

	int GetColor() { return m_iPackedColor; }

	protected void OnColorReplicated()
	{
		ApplyColor(m_iPackedColor);
	}

	// Runs locally on authority and proxies, including streamed-in vehicles.
	// Vehicle adapters override this to apply the color or restore the prefab at 0.
	protected void ApplyColor(int packedColor) {}
}
