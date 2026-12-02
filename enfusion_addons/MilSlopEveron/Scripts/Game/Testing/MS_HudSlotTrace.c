#ifdef MS_HUD_SLOT_TRACE
modded class SCR_InfoDisplayHandler
{
	override void Initialize(notnull SCR_InfoDisplay display)
	{
		super.Initialize(display);
		SCR_InfoDisplaySlotHandler slot = SCR_InfoDisplaySlotHandler.Cast(this);
		if (slot && m_bCanUpdate)
			MS_HudTraceDisplay.TraceSlot(display, slot);
	}
}

class MS_HudTraceDisplay : SCR_InfoDisplay
{
	static void TraceSlot(SCR_InfoDisplay display, SCR_InfoDisplaySlotHandler slot)
	{
		// Keep the configured handler intact: stock displays look it up by exact type.
		int index = display.m_aUpdatableHandlers.Find(slot);
		if (index >= 0)
			display.m_aUpdatableHandlers[index] = new MS_HudSlotTrace(display, slot);
	}
}

class MS_HudSlotTrace : SCR_InfoDisplayHandler
{
	private static ref array<string> s_aDisplays = {};
	private SCR_InfoDisplaySlotHandler m_Slot;
	private int m_iTag;

	void MS_HudSlotTrace(SCR_InfoDisplay display, SCR_InfoDisplaySlotHandler slot)
	{
		m_Slot = slot;
		SetEnabled(true);
		string context = string.Format("display=%1 slot=%2 layout=%3", display.ClassName(), slot.GetSlotName(), display.m_LayoutPath);
		int index = s_aDisplays.Find(context);
		if (index < 0) index = s_aDisplays.Insert(context);
		m_iTag = index + 1;
		string stack;
		for (int tag = m_iTag; tag > 0; tag = tag / 2)
			stack = (tag % 2).ToString() + stack;
		PrintFormat("MS_HUD_TRACE stack=%1 %2", stack, context);
	}

	override void OnUpdate(float timeSlice)
	{
		if (m_Slot.IsEnabled()) TraceSlot(timeSlice, m_iTag);
	}

	// Native crash reports retain function names, but omit the display instance.
	// The Hud0/Hud1 frames read top to bottom match the stack printed at registration.
	private void TraceSlot(float timeSlice, int tag)
	{
		if (tag == 0) m_Slot.OnUpdate(timeSlice);
		else if (tag % 2 == 0) Hud0(timeSlice, tag / 2);
		else Hud1(timeSlice, tag / 2);
	}

	private void Hud0(float timeSlice, int tag) { TraceSlot(timeSlice, tag); }
	private void Hud1(float timeSlice, int tag) { TraceSlot(timeSlice, tag); }
}
#endif
