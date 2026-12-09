[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Attach to a slotted lighting assembly. Powers the day or night circuit by the time of day and switches to the emergency circuit when its parent hull is wrecked.")]
class CBM_InteriorLightsComponentClass : ScriptGameComponentClass {}

class CBM_InteriorLightsComponent : ScriptGameComponent
{
	[Attribute("10", UIWidgets.ComboBox, "Native light circuit used by the interior slots.", enums: ParamEnumArray.FromEnum(ELightType))]
	protected ELightType m_eLightType;

	[Attribute("9", UIWidgets.ComboBox, "Native backup circuit powered while the hull is wrecked.", enums: ParamEnumArray.FromEnum(ELightType))]
	protected ELightType m_eEmergencyLightType;

	[Attribute("3", UIWidgets.ComboBox, "Native circuit powered by day while the hull is intact.", enums: ParamEnumArray.FromEnum(ELightType))]
	protected ELightType m_eDayLightType;

	[Attribute("4", UIWidgets.ComboBox, "Native circuit powered at night while the hull is intact.", enums: ParamEnumArray.FromEnum(ELightType))]
	protected ELightType m_eNightLightType;

	protected BaseLightManagerComponent m_Lights;
	protected SCR_DamageManagerComponent m_Damage;
	protected EventHandlerManagerComponent m_TimeEvents;
	protected bool m_bWrecked;
	protected bool m_bNight;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		GetGame().GetCallqueue().CallLater(ApplyInitialState, 0, false);
	}

	protected void ApplyInitialState()
	{
		IEntity owner = GetOwner();
		m_Lights = BaseLightManagerComponent.Cast(owner.FindComponent(BaseLightManagerComponent));
		IEntity hull = owner.GetParent();
		if (!hull || !m_Lights)
			return;

		m_Damage = SCR_DamageManagerComponent.Cast(hull.FindComponent(SCR_DamageManagerComponent));
		if (!m_Damage)
			return;

		m_Damage.GetOnDamageStateChanged().Insert(OnHullStateChanged);
		TimeAndWeatherManagerEntity time = ChimeraWorld.CastFrom(owner.GetWorld()).GetTimeAndWeatherManager();
		if (time)
		{
			m_bNight = time.IsNightHour(time.GetTimeOfTheDay());
			m_TimeEvents = EventHandlerManagerComponent.Cast(time.FindComponent(EventHandlerManagerComponent));
		}
		if (m_TimeEvents)
		{
			m_TimeEvents.RegisterScriptHandler("OnDayStart", this, OnDayStart, false);
			m_TimeEvents.RegisterScriptHandler("OnNightStart", this, OnNightStart, false);
		}
		OnHullStateChanged(m_Damage.GetState());
	}

	protected void OnHullStateChanged(EDamageState state)
	{
		m_bWrecked = state == EDamageState.DESTROYED;
		m_Lights.SetLightsState(m_eLightType, !m_bWrecked);
		m_Lights.SetLightsState(m_eEmergencyLightType, m_bWrecked);
		ApplyTimeOfDay();
	}

	protected void OnDayStart()
	{
		m_bNight = false;
		ApplyTimeOfDay();
	}

	protected void OnNightStart()
	{
		m_bNight = true;
		ApplyTimeOfDay();
	}

	protected void ApplyTimeOfDay()
	{
		m_Lights.SetLightsState(m_eDayLightType, !m_bWrecked && !m_bNight);
		m_Lights.SetLightsState(m_eNightLightType, !m_bWrecked && m_bNight);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_Damage)
			m_Damage.GetOnDamageStateChanged().Remove(OnHullStateChanged);
		if (m_TimeEvents)
		{
			m_TimeEvents.RemoveScriptHandler("OnDayStart", this, OnDayStart, false);
			m_TimeEvents.RemoveScriptHandler("OnNightStart", this, OnNightStart, false);
		}
		if (GetGame())
			GetGame().GetCallqueue().Remove(ApplyInitialState);
		super.OnDelete(owner);
	}
}
