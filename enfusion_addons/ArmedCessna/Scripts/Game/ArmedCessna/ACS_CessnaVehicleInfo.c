// The Workshop Cessna retains the wheeled HUD's slot handler and adds another.
class ACS_CessnaVehicleInfo : SCR_InfoDisplay
{
	override protected void OnStartDraw(IEntity owner)
	{
		array<string> slots = {};
		for (int index = m_aHandlers.Count() - 1; index >= 0; index--)
		{
			SCR_InfoDisplaySlotHandler handler = SCR_InfoDisplaySlotHandler.Cast(m_aHandlers[index]);
			if (!handler) continue;
			string slot = handler.GetSlotName();
			if (slots.Contains(slot))
				m_aHandlers.Remove(index);
			else
				slots.Insert(slot);
		}
		super.OnStartDraw(owner);
	}
}
