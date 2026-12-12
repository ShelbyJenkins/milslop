[ComponentEditorProps(category: "GameScripted/S105 Sirocco", description: "Lifts the S105 Sirocco and applies its wheel slot offsets.")]
class LBR_S105WheelLiftComponentClass : LBR_WheelLiftComponentClass {}

class LBR_S105WheelLiftComponent : LBR_WheelLiftComponent
{
	protected static const ref array<string> WHEEL_SLOTS = {"Wheel_L01", "Wheel_R01", "Wheel_L02", "Wheel_R02"};
	protected SlotManagerComponent m_WheelSlots;

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		m_WheelSlots = SlotManagerComponent.Cast(owner.FindComponent(SlotManagerComponent));
		if (!m_Signals || !m_WheelSlots)
			return;

		array<string> axes = {"X", "Y", "Z"};
		foreach (int index, string name : WHEEL_SLOTS)
		{
			vector offset = GetWheelOffset(name);
			string signal = "LBR_S105Offset" + index.ToString();
			foreach (int axis, string suffix : axes)
				m_Signals.SetSignalValue(m_Signals.AddOrFindSignal(signal + suffix), offset[axis]);
		}
	}

	protected vector GetWheelOffset(string name)
	{
		if (!m_WheelSlots)
			return vector.Zero;

		LBR_WheelSlotInfo slot = LBR_WheelSlotInfo.Cast(m_WheelSlots.GetSlotByName(name));
		if (slot)
			return slot.GetBodyOffset();
		return vector.Zero;
	}

#ifdef WORKBENCH
	protected static const ref array<string> WHEEL_MOUNTS = {"v_suspension_01", "v_suspension_02", "v_suspension_03", "v_suspension_04"};

	override protected vector GetSuspensionOffset(string boneName)
	{
		int index = WHEEL_MOUNTS.Find(boneName);
		if (index >= 0)
			return GetWheelOffset(WHEEL_SLOTS[index]);
		return vector.Zero;
	}
#endif
}
