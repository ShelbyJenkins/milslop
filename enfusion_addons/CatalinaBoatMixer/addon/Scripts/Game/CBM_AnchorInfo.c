//! Boat HUD integration. Physics Moorings remains the source of replicated anchor state.
[BaseContainerProps(configRoot: true)]
class CBM_AnchorInfo : SCR_InfoDisplayExtended
{
	protected TextWidget m_wCount;
	protected TextWidget m_wBroken;
	protected TextWidget m_wThrottle;
	protected RichTextWidget m_wHelmMode;
	protected TextWidget m_wRudder;
	protected CanvasWidget m_wAnchorIcon;
	protected ref array<ref CanvasWidgetCommand> m_aIconCommands = {};
	protected ref array<PM_BoatAnchorComponent> m_aAnchors = {};
	protected float m_fRefreshIn;
	protected float m_fIconScale;
	protected bool m_bIconBroken;

	override void DisplayStartDraw(IEntity owner)
	{
		if (!m_wRoot)
			return;
		m_wCount = TextWidget.Cast(m_wRoot.FindAnyWidget("AnchorCount"));
		m_wBroken = TextWidget.Cast(m_wRoot.FindAnyWidget("AnchorBroken"));
		m_wThrottle = TextWidget.Cast(m_wRoot.FindAnyWidget("ThrottlePosition"));
		m_wHelmMode = RichTextWidget.Cast(m_wRoot.FindAnyWidget("HelmMode"));
		m_wRudder = TextWidget.Cast(m_wRoot.FindAnyWidget("RudderPosition"));
		m_wAnchorIcon = CanvasWidget.Cast(m_wRoot.FindAnyWidget("AnchorIcon"));
		m_fIconScale = 0;
		Refresh(owner);
	}

	override void DisplayUpdate(IEntity owner, float timeSlice)
	{
		m_fRefreshIn -= timeSlice;
		if (m_fRefreshIn <= 0)
			Refresh(owner);
	}

	override void DisplayOnResumed()
	{
		Refresh(GetOwnerEntity());
	}

	protected void Refresh(IEntity owner)
	{
		if (!m_wRoot || !m_wCount)
			return;
		m_fRefreshIn = 0.2;
		PM_BoatAnchorComponent.GetOnBoat(owner, m_aAnchors);
		int deployed;
		int broken;
		foreach (PM_BoatAnchorComponent anchor : m_aAnchors)
		{
			if (anchor.IsDeployed())
				deployed++;
			if (anchor.HasBrokenLine())
				broken++;
		}
		m_wCount.SetText(string.Format("%1/%2", deployed, m_aAnchors.Count()));
		if (m_wBroken)
		{
			m_wBroken.SetText(string.Format("%1 BROKEN", broken));
			m_wBroken.SetVisible(broken > 0);
		}
		BuildIcon(broken > 0);
		bool anchorsVisible = deployed > 0 || broken > 0;
		m_wCount.SetVisible(anchorsVisible);
		Widget iconFrame = m_wRoot.FindAnyWidget("AnchorIconFrame");
		if (iconFrame) iconFrame.SetVisible(anchorsVisible);
		CBM_HelmComponent helm = CBM_HelmComponent.Find(owner);
		bool throttleVisible = helm && helm.IsHelmHoldEnabled();
		if (m_wHelmMode)
		{
			m_wHelmMode.SetVisible(helm != null);
			string mode = "DIRECT";
			string nextMode = "Helm Hold";
			if (throttleVisible)
			{
				mode = "HELM HOLD";
				nextMode = "Direct";
			}
			m_wHelmMode.SetText(string.Format("%1   <action name='CBM_ToggleHelmHold'/> %2", mode, nextMode));
		}
		if (m_wThrottle)
		{
			m_wThrottle.SetVisible(throttleVisible);
			if (throttleVisible)
			{
				float throttle = helm.GetHeldThrottle();
				string direction = "NEUTRAL";
				if (throttle > 0) direction = "AHEAD";
				else if (throttle < 0) direction = "ASTERN";
				m_wThrottle.SetText(string.Format("THR %1% %2", (Math.AbsFloat(throttle) * 100).ToString(-1, 1), direction));
			}
		}
		if (m_wRudder)
		{
			m_wRudder.SetVisible(throttleVisible);
			if (throttleVisible)
			{
				float rudder = helm.GetHeldRudder();
				string side = "CENTRE";
				if (rudder > 0) side = "STARBOARD";
				else if (rudder < 0) side = "PORT";
				m_wRudder.SetText(string.Format("RUD %1% %2", (Math.AbsFloat(rudder) * 100).ToString(-1, 1), side));
			}
		}
		bool show = (anchorsVisible || helm != null) && IsLocalPilot(owner);
		if (m_bShown != show)
			Show(show);
	}

	protected bool IsLocalPilot(IEntity boat)
	{
		if (!m_PlayerController)
			return false;
		ChimeraCharacter character = ChimeraCharacter.Cast(m_PlayerController.GetControlledEntity());
		if (!character || CompartmentAccessComponent.GetVehicleIn(character) != boat)
			return false;
		CompartmentAccessComponent access = character.GetCompartmentAccessComponent();
		if (!access)
			return false;
		BaseCompartmentSlot slot = access.GetCompartment();
		return slot && slot.GetType() == ECompartmentType.PILOT && slot.GetOccupant() == character;
	}

	protected void BuildIcon(bool broken)
	{
		if (!m_wAnchorIcon)
			return;
		float width, height;
		m_wAnchorIcon.GetScreenSize(width, height);
		float scale = Math.Min(width, height) / 36;
		if (scale <= 0 || (Math.AbsFloat(scale - m_fIconScale) < 0.001 && broken == m_bIconBroken))
			return;
		m_fIconScale = scale;
		m_bIconBroken = broken;
		m_aIconCommands.Clear();
		ref array<float> ring = {};
		m_wAnchorIcon.TessellateCircle("18 7 0", 4, 16, ring);
		AddStroke(ring, true);
		AddStroke({18, 11, 18, 31});
		AddStroke({10, 15, 26, 15});
		AddStroke({4, 21, 6, 26, 11, 30, 18, 32, 25, 30, 30, 26, 32, 21});
		AddStroke({3, 26, 4, 21, 9, 23});
		AddStroke({27, 23, 32, 21, 33, 26});
		m_wAnchorIcon.SetDrawCommands(m_aIconCommands);
	}

	protected void AddStroke(array<float> vertices, bool closed = false)
	{
		// Canvas coordinates are physical pixels; layout dimensions follow the user's UI scale.
		for (int i = 0; i < vertices.Count(); i++)
			vertices[i] = vertices[i] * m_fIconScale;
		LineDrawCommand stroke = new LineDrawCommand();
		stroke.m_Vertices = vertices;
		stroke.m_fWidth = 2.6 * m_fIconScale;
		stroke.m_fOutlineWidth = 0.35 * m_fIconScale;
		stroke.m_iOutlineColor = 0xA0000000;
		stroke.m_iColor = GUIColors.ENABLED.PackToInt();
		if (m_bIconBroken)
			stroke.m_iColor = Color.FromRGBA(255, 64, 51, 255).PackToInt();
		stroke.m_bShouldEnclose = closed;
		m_aIconCommands.Insert(stroke);
	}

	override void DisplayStopDraw(IEntity owner)
	{
		m_wCount = null;
		m_wBroken = null;
		m_wThrottle = null;
		m_wHelmMode = null;
		m_wRudder = null;
		m_wAnchorIcon = null;
		m_aIconCommands.Clear();
		m_aAnchors.Clear();
	}
}
